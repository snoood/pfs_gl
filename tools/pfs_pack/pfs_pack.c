/*
 * pfs_pack - build a .pfs asset pack from a text manifest.
 *
 *   pfs_pack <manifest.txt> <out.pfs>     build a pack
 *   pfs_pack --list <pack.pfs>             show what's inside
 *
 * Manifest: one directive per line, '#' starts a comment, fields are
 * separated by whitespace, file paths are relative to the manifest.
 *
 *   image  <name> <file.png|bmp|tga> [repeat] [smooth]
 *   frame  <set> <image> <x> <y> <w> <h> <hot_x> <hot_y>
 *   grid   <set> <image> <cell_w> <cell_h> <hot_x> <hot_y> <col,row> [col,row ...]
 *   music  <name> <file.ogg|wav>
 *   sound  <name> <file.wav|ogg>
 *   data   <name> <file>
 *
 * "frame" and "grid" append to a named frame set, in order, so a set can
 * be built from several lines (and may mix images). Every input is
 * validated: images must decode, frames must lie inside their image,
 * audio must be a readable OGG Vorbis or WAV.
 *
 * No SDL / GL needed - only the C library and the vendored stb files.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "stb_image.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#include "pfs_pack_format.h"

typedef struct {
    int image, x, y, w, h, hx, hy;
} frame_rec;

typedef struct {
    char name[PFS_PACK_NAME_MAX];
    unsigned type, flags;
    unsigned char *data;       /* blob to write */
    size_t size;
    int img_w, img_h;          /* IMAGE */
    frame_rec *frames;         /* FRAMES (serialised at the end) */
    int frame_count, frame_cap;
    char src[512];             /* for messages */
} entry;

static entry *E;
static int NE, CAPE;
static const char *g_manifest;
static int g_line;

static void die(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (g_line) fprintf(stderr, "%s:%d: ", g_manifest, g_line);
    else fprintf(stderr, "pfs_pack: ");
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    exit(1);
}

static unsigned char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) die("cannot open '%s'", path);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) die("cannot size '%s'", path);
    unsigned char *buf = malloc((size_t)n + 1);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) die("cannot read '%s'", path);
    fclose(f);
    *size = (size_t)n;
    return buf;
}

static const char *type_name(unsigned t)
{
    switch (t) {
    case PFS_PACK_IMAGE: return "image";
    case PFS_PACK_FRAMES: return "frames";
    case PFS_PACK_MUSIC: return "music";
    case PFS_PACK_SOUND: return "sound";
    case PFS_PACK_DATA: return "data";
    }
    return "?";
}

static int find(unsigned type, const char *name)
{
    for (int i = 0; i < NE; i++)
        if (E[i].type == type && !strcmp(E[i].name, name)) return i;
    return -1;
}

static entry *add(unsigned type, const char *name)
{
    if (strlen(name) >= PFS_PACK_NAME_MAX) die("name '%s' is too long (max %d)", name, PFS_PACK_NAME_MAX - 1);
    if (find(type, name) >= 0) die("duplicate %s '%s'", type_name(type), name);
    if (NE == CAPE) {
        CAPE = CAPE ? CAPE * 2 : 64;
        E = realloc(E, sizeof *E * CAPE);
        if (!E) die("out of memory");
    }
    entry *e = &E[NE++];
    memset(e, 0, sizeof *e);
    strcpy(e->name, name);
    e->type = type;
    return e;
}

static void load_blob(entry *e, const char *dir, const char *file)
{
    int absolute = file[0] == '/' || file[0] == '\\' ||
                   (file[0] && file[1] == ':');          /* C:\... on Windows */
    snprintf(e->src, sizeof e->src, "%s%s", absolute ? "" : dir, file);
    e->data = read_file(e->src, &e->size);
}

/* Check the bytes are audio we can play; returns a description. */
static void check_audio(entry *e, char *desc, size_t n)
{
    if (e->size >= 4 && !memcmp(e->data, "OggS", 4)) {
        int err = 0;
        stb_vorbis *v = stb_vorbis_open_memory(e->data, (int)e->size, &err, NULL);
        if (!v) die("'%s' is not a valid Ogg Vorbis file (error %d)", e->src, err);
        stb_vorbis_info info = stb_vorbis_get_info(v);
        unsigned len = stb_vorbis_stream_length_in_samples(v);
        snprintf(desc, n, "ogg %u Hz %dch %.2fs", info.sample_rate, info.channels,
                 info.sample_rate ? (double)len / info.sample_rate : 0.0);
        stb_vorbis_close(v);
    } else if (e->size >= 44 && !memcmp(e->data, "RIFF", 4) && !memcmp(e->data + 8, "WAVE", 4)) {
        /* light check of the fmt chunk; SDL does the real decode at runtime */
        size_t p = 12;
        unsigned rate = 0, ch = 0, bits = 0, fmt = 0;
        while (p + 8 <= e->size) {
            unsigned id = pfs_rd32(e->data + p), sz = pfs_rd32(e->data + p + 4);
            if (id == 0x20746d66 /* "fmt " */ && sz >= 16 && p + 8 + 16 <= e->size) {
                fmt = e->data[p + 8] | e->data[p + 9] << 8;
                ch = e->data[p + 10] | e->data[p + 11] << 8;
                rate = pfs_rd32(e->data + p + 12);
                bits = e->data[p + 22] | e->data[p + 23] << 8;
                break;
            }
            p += 8 + sz + (sz & 1);
        }
        if (!rate || !ch) die("'%s' has no usable WAV fmt chunk", e->src);
        if (fmt != 1 && fmt != 3 && fmt != 0xFFFE) die("'%s' is a compressed WAV (format %u); use PCM or OGG", e->src, fmt);
        snprintf(desc, n, "wav %u Hz %uch %u-bit", rate, ch, bits);
    } else {
        die("'%s' is neither OGG Vorbis nor WAV", e->src);
    }
}

static void add_frame(entry *set, int img, int x, int y, int w, int h, int hx, int hy)
{
    const entry *im = &E[img];
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > im->img_w || y + h > im->img_h)
        die("frame %d,%d %dx%d is outside image '%s' (%dx%d)", x, y, w, h, im->name, im->img_w, im->img_h);
    if (set->frame_count == set->frame_cap) {
        set->frame_cap = set->frame_cap ? set->frame_cap * 2 : 16;
        set->frames = realloc(set->frames, sizeof *set->frames * set->frame_cap);
        if (!set->frames) die("out of memory");
    }
    set->frames[set->frame_count++] = (frame_rec){ img, x, y, w, h, hx, hy };
}

static entry *frame_set(const char *name)
{
    int i = find(PFS_PACK_FRAMES, name);
    return i >= 0 ? &E[i] : add(PFS_PACK_FRAMES, name);
}

static int image_ref(const char *name)
{
    int i = find(PFS_PACK_IMAGE, name);
    if (i < 0) die("unknown image '%s' (declare it with 'image' first)", name);
    return i;
}

static int to_int(const char *s)
{
    char *end;
    long v = strtol(s, &end, 10);
    if (!*s || *end) die("expected a number, got '%s'", s);
    return (int)v;
}

static void parse_manifest(const char *path)
{
    size_t size;
    char *text = (char *)read_file(path, &size);
    text[size] = 0;

    char dir[512] = "";
    const char *slash = strrchr(path, '/');
#ifdef _WIN32
    const char *bs = strrchr(path, '\\');
    if (bs && (!slash || bs > slash)) slash = bs;
#endif
    if (slash) snprintf(dir, sizeof dir, "%.*s/", (int)(slash - path), path);

    g_manifest = path;
    char *next = text;
    while (next && *next) {
        char *line = next;
        char *nl = strchr(line, '\n');
        if (nl) { *nl = 0; next = nl + 1; } else next = NULL;
        g_line++;

        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        /* split on spaces / tabs / CR */
        char *tok[64];
        int nt = 0;
        for (char *c = line; *c && nt < 64;) {
            while (*c == ' ' || *c == '\t' || *c == '\r') *c++ = 0;
            if (!*c) break;
            tok[nt++] = c;
            while (*c && *c != ' ' && *c != '\t' && *c != '\r') c++;
        }
        if (!nt) continue;
        const char *cmd = tok[0];

        if (!strcmp(cmd, "image")) {
            if (nt < 3) die("usage: image <name> <file> [repeat] [smooth]");
            entry *e = add(PFS_PACK_IMAGE, tok[1]);
            load_blob(e, dir, tok[2]);
            int n;
            if (!stbi_info_from_memory(e->data, (int)e->size, &e->img_w, &e->img_h, &n))
                die("'%s' is not a PNG/BMP/TGA image (%s)", e->src, stbi_failure_reason());
            for (int i = 3; i < nt; i++) {
                if (!strcmp(tok[i], "repeat")) e->flags |= PFS_PACK_IMG_REPEAT;
                else if (!strcmp(tok[i], "smooth")) e->flags |= PFS_PACK_IMG_SMOOTH;
                else die("unknown image option '%s'", tok[i]);
            }
        } else if (!strcmp(cmd, "frame")) {
            if (nt != 9) die("usage: frame <set> <image> <x> <y> <w> <h> <hot_x> <hot_y>");
            int img = image_ref(tok[2]);
            add_frame(frame_set(tok[1]), img, to_int(tok[3]), to_int(tok[4]), to_int(tok[5]),
                      to_int(tok[6]), to_int(tok[7]), to_int(tok[8]));
        } else if (!strcmp(cmd, "grid")) {
            if (nt < 8) die("usage: grid <set> <image> <cell_w> <cell_h> <hot_x> <hot_y> <col,row>...");
            int img = image_ref(tok[2]);
            int cw = to_int(tok[3]), ch = to_int(tok[4]), hx = to_int(tok[5]), hy = to_int(tok[6]);
            entry *set = frame_set(tok[1]);
            for (int i = 7; i < nt; i++) {
                int c, r;
                char extra;
                if (sscanf(tok[i], "%d,%d%c", &c, &r, &extra) != 2) die("expected col,row, got '%s'", tok[i]);
                add_frame(set, img, c * cw, r * ch, cw, ch, hx, hy);
            }
        } else if (!strcmp(cmd, "music") || !strcmp(cmd, "sound")) {
            if (nt != 3) die("usage: %s <name> <file>", cmd);
            entry *e = add(cmd[0] == 'm' ? PFS_PACK_MUSIC : PFS_PACK_SOUND, tok[1]);
            load_blob(e, dir, tok[2]);
            char desc[128];
            check_audio(e, desc, sizeof desc);
        } else if (!strcmp(cmd, "data")) {
            if (nt != 3) die("usage: data <name> <file>");
            load_blob(add(PFS_PACK_DATA, tok[1]), dir, tok[2]);
        } else {
            die("unknown directive '%s'", cmd);
        }
    }
    g_line = 0;
    free(text);
}

static void put32(unsigned char *p, unsigned v)
{
    p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; p[2] = (v >> 16) & 0xFF; p[3] = (v >> 24) & 0xFF;
}

static void put64(unsigned char *p, unsigned long long v)
{
    put32(p, (unsigned)(v & 0xFFFFFFFFu));
    put32(p + 4, (unsigned)(v >> 32));
}

static void write_pack(const char *out)
{
    /* serialise frame sets */
    for (int i = 0; i < NE; i++) {
        entry *e = &E[i];
        if (e->type != PFS_PACK_FRAMES) continue;
        e->size = 4 + (size_t)e->frame_count * PFS_PACK_FRAME_REC;
        e->data = calloc(1, e->size);
        put32(e->data, (unsigned)e->frame_count);
        for (int k = 0; k < e->frame_count; k++) {
            unsigned char *r = e->data + 4 + (size_t)k * PFS_PACK_FRAME_REC;
            const frame_rec *f = &e->frames[k];
            put32(r, (unsigned)f->image);
            put32(r + 4, (unsigned)f->x);  put32(r + 8, (unsigned)f->y);
            put32(r + 12, (unsigned)f->w); put32(r + 16, (unsigned)f->h);
            put32(r + 20, (unsigned)f->hx); put32(r + 24, (unsigned)f->hy);
        }
    }

    size_t head = PFS_PACK_HEADER + (size_t)NE * PFS_PACK_DIRENT;
    unsigned char *dirbuf = calloc(1, head);
    memcpy(dirbuf, PFS_PACK_MAGIC, 8);
    put32(dirbuf + 8, PFS_PACK_VERSION);
    put32(dirbuf + 12, (unsigned)NE);

    size_t off = (head + PFS_PACK_ALIGN - 1) & ~(size_t)(PFS_PACK_ALIGN - 1);
    size_t *offs = calloc((size_t)NE + 1, sizeof *offs);
    for (int i = 0; i < NE; i++) {
        unsigned char *d = dirbuf + PFS_PACK_HEADER + (size_t)i * PFS_PACK_DIRENT;
        memcpy(d, E[i].name, strlen(E[i].name));
        put32(d + 40, E[i].type);
        put32(d + 44, E[i].flags);
        put64(d + 48, off);
        put64(d + 56, E[i].size);
        offs[i] = off;
        off = (off + E[i].size + PFS_PACK_ALIGN - 1) & ~(size_t)(PFS_PACK_ALIGN - 1);
    }

    FILE *f = fopen(out, "wb");
    if (!f) die("cannot write '%s'", out);
    fwrite(dirbuf, 1, head, f);
    static const unsigned char zero[PFS_PACK_ALIGN];
    size_t pos = head;
    for (int i = 0; i < NE; i++) {
        fwrite(zero, 1, offs[i] - pos, f);
        fwrite(E[i].data, 1, E[i].size, f);
        pos = offs[i] + E[i].size;
    }
    if (fclose(f) != 0) die("error writing '%s'", out);
    printf("pfs_pack: wrote %s (%d entries, %zu bytes)\n", out, NE, pos);
    free(offs);
    free(dirbuf);
}

static int list_pack(const char *path)
{
    size_t size;
    unsigned char *b = read_file(path, &size);
    if (size < PFS_PACK_HEADER || memcmp(b, PFS_PACK_MAGIC, 8)) die("'%s' is not a pfs pack", path);
    unsigned n = pfs_rd32(b + 12);
    if (PFS_PACK_HEADER + (size_t)n * PFS_PACK_DIRENT > size) die("'%s' is truncated", path);
    printf("%s: version %u, %u entries, %zu bytes\n", path, pfs_rd32(b + 8), n, size);
    for (unsigned i = 0; i < n; i++) {
        const unsigned char *d = b + PFS_PACK_HEADER + (size_t)i * PFS_PACK_DIRENT;
        char name[PFS_PACK_NAME_MAX];
        memcpy(name, d, sizeof name);
        name[PFS_PACK_NAME_MAX - 1] = 0;
        unsigned type = pfs_rd32(d + 40), flags = pfs_rd32(d + 44);
        unsigned long long off = pfs_rd64(d + 48), sz = pfs_rd64(d + 56);
        printf("  %3u  %-7s %-24s %9llu bytes", i, type_name(type), name, sz);
        if (off + sz > size) { printf("  (out of range!)\n"); continue; }
        const unsigned char *data = b + off;
        if (type == PFS_PACK_IMAGE) {
            int w, h, c;
            if (stbi_info_from_memory(data, (int)sz, &w, &h, &c)) printf("  %dx%d", w, h);
            if (flags & PFS_PACK_IMG_REPEAT) printf(" repeat");
            if (flags & PFS_PACK_IMG_SMOOTH) printf(" smooth");
        } else if (type == PFS_PACK_FRAMES && sz >= 4) {
            printf("  %u frames", pfs_rd32(data));
        } else if (type == PFS_PACK_MUSIC || type == PFS_PACK_SOUND) {
            entry tmp;
            memset(&tmp, 0, sizeof tmp);
            tmp.data = (unsigned char *)data;
            tmp.size = (size_t)sz;
            snprintf(tmp.src, sizeof tmp.src, "%s", name);
            char desc[128];
            check_audio(&tmp, desc, sizeof desc);
            printf("  %s", desc);
        }
        putchar('\n');
    }
    free(b);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--list")) return list_pack(argv[2]);
    if (argc != 3 || argv[1][0] == '-') {
        fprintf(stderr, "usage: pfs_pack <manifest> <out.pfs>\n       pfs_pack --list <pack.pfs>\n");
        return 2;
    }
    parse_manifest(argv[1]);
    if (!NE) die("manifest '%s' has no entries", argv[1]);
    write_pack(argv[2]);
    return 0;
}
