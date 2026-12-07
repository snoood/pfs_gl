/* pfs_pack.c - loading .pfs asset packs built by tools/pfs_pack. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pfs_internal.h"
#include "pfs_pack_format.h"

typedef struct pack_entry {
    char name[PFS_PACK_NAME_MAX];
    unsigned type, flags;
    const uint8_t *data;
    size_t size;
    pfs_image *image;          /* IMAGE  */
    pfs_frame *frames;         /* FRAMES */
    int frame_count;
    pfs_music *music;          /* MUSIC  */
    pfs_sound *sound;          /* SOUND (decoded at load) */
} pack_entry;

struct pfs_pack {
    const uint8_t *buf;
    size_t size;
    int owned;                 /* buf was read from a file: free it */
    pack_entry *e;
    int count;
    pfs_sound **sounds;        /* sound entries in manifest order */
    int sound_count;
    struct pfs_pack *next;
};

static pfs_pack *s_packs;      /* all loaded packs, freed at exit */

static pfs_pack *fail(pfs_pack *p, const char *path, const char *why)
{
    fprintf(stderr, "pfs: pack %s: %s\n", path, why);
    pfs_pack_free(p);
    return NULL;
}

static pfs_pack *pack_new(void)
{
    pfs_pack *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->next = s_packs;
    s_packs = p;
    return p;
}

static pfs_pack *pack_open(pfs_pack *p, const char *path);

pfs_pack *pfs_pack_load(const char *path)
{
    pfs_pack *p = pack_new();
    if (!p) return NULL;
    p->buf = plat_read_file(path, &p->size);
    if (!p->buf) return fail(p, path, "cannot read file");
    p->owned = 1;
    return pack_open(p, path);
}

pfs_pack *pfs_pack_load_memory(const void *data, size_t size)
{
    pfs_pack *p = pack_new();
    if (!p) return NULL;
    if (!data) return fail(p, "(memory)", "no data");
    p->buf = data;
    p->size = size;
    return pack_open(p, "(memory)");
}

/* Parse p->buf / p->size and build the engine objects. */
static pfs_pack *pack_open(pfs_pack *p, const char *path)
{
    if (p->size < PFS_PACK_HEADER || memcmp(p->buf, PFS_PACK_MAGIC, 8))
        return fail(p, path, "not a pfs pack");
    if (pfs_rd32(p->buf + 8) != PFS_PACK_VERSION)
        return fail(p, path, "unsupported pack version");
    p->count = (int)pfs_rd32(p->buf + 12);
    if ((size_t)p->count * PFS_PACK_DIRENT + PFS_PACK_HEADER > p->size)
        return fail(p, path, "truncated directory");
    p->e = calloc((size_t)p->count + 1, sizeof *p->e);
    if (!p->e) return fail(p, path, "out of memory");

    /* Pass 1: directory + raw blobs */
    for (int i = 0; i < p->count; i++) {
        const uint8_t *d = p->buf + PFS_PACK_HEADER + (size_t)i * PFS_PACK_DIRENT;
        pack_entry *e = &p->e[i];
        memcpy(e->name, d, PFS_PACK_NAME_MAX);
        e->name[PFS_PACK_NAME_MAX - 1] = 0;
        e->type = pfs_rd32(d + 40);
        e->flags = pfs_rd32(d + 44);
        unsigned long long off = pfs_rd64(d + 48), sz = pfs_rd64(d + 56);
        if (off > p->size || sz > p->size - off) return fail(p, path, "entry out of range");
        e->data = p->buf + off;
        e->size = (size_t)sz;
    }

    /* Pass 2: build engine objects (images first, frames refer to them) */
    for (int i = 0; i < p->count; i++) {
        pack_entry *e = &p->e[i];
        if (e->type == PFS_PACK_IMAGE) {
            int fl = ((e->flags & PFS_PACK_IMG_REPEAT) ? PFS_IMAGE_REPEAT : 0) |
                     ((e->flags & PFS_PACK_IMG_SMOOTH) ? PFS_IMAGE_SMOOTH : 0);
            e->image = pfs_image_load_memory(e->data, e->size, fl);
            if (!e->image) return fail(p, path, e->name);
        } else if (e->type == PFS_PACK_MUSIC) {
            e->music = pfs_music_load_memory(e->data, e->size, 0);
            if (!e->music) return fail(p, path, e->name);
        } else if (e->type == PFS_PACK_SOUND) {
            e->sound = pfs_sound_load_memory(e->data, e->size);
            if (!e->sound) return fail(p, path, e->name);
            pfs_sound **ns = realloc(p->sounds, sizeof *ns * (size_t)(p->sound_count + 1));
            if (!ns) return fail(p, path, "out of memory");
            p->sounds = ns;
            p->sounds[p->sound_count++] = e->sound;
        }
    }
    for (int i = 0; i < p->count; i++) {
        pack_entry *e = &p->e[i];
        if (e->type != PFS_PACK_FRAMES) continue;
        if (e->size < 4) return fail(p, path, "bad frame set");
        int n = (int)pfs_rd32(e->data);
        if ((size_t)n * PFS_PACK_FRAME_REC + 4 > e->size) return fail(p, path, "bad frame set");
        e->frames = calloc((size_t)n + 1, sizeof *e->frames);
        e->frame_count = n;
        for (int k = 0; k < n; k++) {
            const uint8_t *r = e->data + 4 + (size_t)k * PFS_PACK_FRAME_REC;
            unsigned img = pfs_rd32(r);
            if (img >= (unsigned)p->count || p->e[img].type != PFS_PACK_IMAGE)
                return fail(p, path, "frame refers to a missing image");
            pfs_frame *f = &e->frames[k];
            f->image = p->e[img].image;
            f->x = (int)pfs_rd32(r + 4);  f->y = (int)pfs_rd32(r + 8);
            f->w = (int)pfs_rd32(r + 12); f->h = (int)pfs_rd32(r + 16);
            f->hot_x = (int)pfs_rd32(r + 20); f->hot_y = (int)pfs_rd32(r + 24);
        }
    }
    fprintf(stderr, "pfs: loaded pack %s (%d entries, %zu bytes)\n", path, p->count, p->size);
    return p;
}

void pfs_pack_free(pfs_pack *p)
{
    if (!p) return;
    for (pfs_pack **q = &s_packs; *q; q = &(*q)->next)
        if (*q == p) { *q = p->next; break; }
    for (int i = 0; p->e && i < p->count; i++) {
        pfs_image_free(p->e[i].image);
        pfs_music_free(p->e[i].music);     /* stops it if playing */
        pfs_sound_free(p->e[i].sound);
        free(p->e[i].frames);
    }
    free(p->e);
    free(p->sounds);
    if (p->owned) free((void *)p->buf);
    free(p);
}

void packs_free_all(void)
{
    while (s_packs) pfs_pack_free(s_packs);
}

static pack_entry *find(pfs_pack *p, unsigned type, const char *name)
{
    if (!p || !name) return NULL;
    for (int i = 0; i < p->count; i++)
        if (p->e[i].type == type && !strcmp(p->e[i].name, name)) return &p->e[i];
    fprintf(stderr, "pfs: pack has no %s named \"%s\"\n",
            type == PFS_PACK_IMAGE ? "image" : type == PFS_PACK_FRAMES ? "frame set" :
            type == PFS_PACK_MUSIC ? "music" : type == PFS_PACK_SOUND ? "sound" : "data", name);
    return NULL;
}

pfs_image *pfs_pack_image(pfs_pack *p, const char *name)
{
    pack_entry *e = find(p, PFS_PACK_IMAGE, name);
    return e ? e->image : NULL;
}

const pfs_frame *pfs_pack_frames(pfs_pack *p, const char *name, int *count)
{
    pack_entry *e = find(p, PFS_PACK_FRAMES, name);
    if (count) *count = e ? e->frame_count : 0;
    return e ? e->frames : NULL;
}

pfs_music *pfs_pack_music(pfs_pack *p, const char *name)
{
    pack_entry *e = find(p, PFS_PACK_MUSIC, name);
    return e ? e->music : NULL;
}

static const void *raw(pfs_pack *p, unsigned type, const char *name, size_t *size)
{
    pack_entry *e = find(p, type, name);
    if (size) *size = e ? e->size : 0;
    return e ? e->data : NULL;
}

pfs_sound *pfs_pack_sound(pfs_pack *p, const char *name)
{
    pack_entry *e = find(p, PFS_PACK_SOUND, name);
    return e ? e->sound : NULL;
}

int pfs_pack_sound_count(pfs_pack *p) { return p ? p->sound_count : 0; }

pfs_sound *pfs_pack_sound_at(pfs_pack *p, int index)
{
    return p && index >= 0 && index < p->sound_count ? p->sounds[index] : NULL;
}
const void *pfs_pack_data(pfs_pack *p, const char *name, size_t *size)  { return raw(p, PFS_PACK_DATA, name, size); }
