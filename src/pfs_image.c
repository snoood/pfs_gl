/* pfs_image.c - GPU images and the CPU-side canvas used to build them. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pfs_internal.h"
#include "stb_image.h"

pfs_image *pfs_image_create(int w, int h, const uint8_t *rgba, int flags)
{
    if (w <= 0 || h <= 0) return NULL;
    pfs_image *img = calloc(1, sizeof *img);
    if (!img) return NULL;
    img->w = w; img->h = h; img->flags = flags;

    GLint filter = (flags & PFS_IMAGE_SMOOTH) ? GL_LINEAR : GL_NEAREST;
    GLint wrap = (flags & PFS_IMAGE_REPEAT) ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glGenTextures(1, &img->tex);
    glBindTexture(GL_TEXTURE_2D, img->tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);

    img->next = G.images;
    G.images = img;
    return img;
}

pfs_image *pfs_image_load_memory(const void *data, size_t size, int flags)
{
    int w, h, n;
    stbi_uc *px = stbi_load_from_memory(data, (int)size, &w, &h, &n, 4);
    if (!px) {
        fprintf(stderr, "pfs: image decode failed: %s\n", stbi_failure_reason());
        return NULL;
    }
    pfs_image *img = pfs_image_create(w, h, px, flags);
    stbi_image_free(px);
    return img;
}

pfs_image *pfs_image_load(const char *path, int flags)
{
    size_t size = 0;
    void *buf = plat_read_file(path, &size);
    if (!buf) return NULL;
    pfs_image *img = pfs_image_load_memory(buf, size, flags);
    if (!img) fprintf(stderr, "pfs: could not load image %s\n", path);
    free(buf);
    return img;
}

void pfs_image_free(pfs_image *img)
{
    if (!img) return;
    if (G.observer.image == img) G.observer.image = NULL;
    font_forget_image(img);
    for (pfs_image **p = &G.images; *p; p = &(*p)->next)
        if (*p == img) { *p = img->next; break; }
    glDeleteTextures(1, &img->tex);
    free(img->px);
    free(img);
}

void images_free_all(void)
{
    while (G.images) pfs_image_free(G.images);
}

int pfs_image_width(const pfs_image *img)  { return img ? img->w : 0; }
int pfs_image_height(const pfs_image *img) { return img ? img->h : 0; }

/* ---------------------------------------------------------------- */
/* Painting. The CPU copy is read back from the texture the first time
 * it is needed and kept with the image, so paint persists until the
 * image is freed. */

static uint8_t *image_pixels(pfs_image *img)
{
    if (img->px) return img->px;
    img->px = malloc((size_t)img->w * img->h * 4);
    if (!img->px) return NULL;
    glBindTexture(GL_TEXTURE_2D, img->tex);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, img->px);
    return img->px;
}

static int wrap(int v, int n) { v %= n; return v < 0 ? v + n : v; }

/* Blend a straight-alpha colour over one pixel ("over"). */
static void blend(uint8_t *d, unsigned r, unsigned g, unsigned b, unsigned sa)
{
    if (sa == 0) return;
    if (sa == 255) { d[0] = r; d[1] = g; d[2] = b; d[3] = 255; return; }
    unsigned keep = d[3] * (255 - sa);               /* dst weight, x255 */
    unsigned oa = sa * 255 + keep;                   /* out alpha, x255 */
    unsigned sc[3] = { r, g, b };
    for (int k = 0; k < 3; k++)
        d[k] = (uint8_t)((sc[k] * sa * 255 + d[k] * keep + oa / 2) / oa);
    d[3] = (uint8_t)((oa + 127) / 255);
}

/* A paint operation on one image: clips or wraps destination pixels and
 * tracks the rectangle to upload afterwards. */
typedef struct paint_op {
    pfs_image *img;
    uint8_t *px;
    int rep;
    int x0, y0, x1, y1;   /* dirty rect, inclusive; x1 < 0 = nothing */
} paint_op;

static int paint_begin(paint_op *op, pfs_image *img)
{
    op->img = img;
    op->px = image_pixels(img);
    op->rep = img->flags & PFS_IMAGE_REPEAT;
    op->x0 = img->w; op->y0 = img->h; op->x1 = op->y1 = -1;
    return op->px != NULL;
}

/* Destination pixel (i, j) -> its bytes, or NULL if off a non-repeating image. */
static uint8_t *paint_at(paint_op *op, int i, int j)
{
    const pfs_image *img = op->img;
    if (op->rep) { i = wrap(i, img->w); j = wrap(j, img->h); }
    else if (i < 0 || j < 0 || i >= img->w || j >= img->h) return NULL;
    if (i < op->x0) op->x0 = i;
    if (i > op->x1) op->x1 = i;
    if (j < op->y0) op->y0 = j;
    if (j > op->y1) op->y1 = j;
    return op->px + ((size_t)j * img->w + i) * 4;
}

static void paint_end(paint_op *op)
{
    if (op->x1 < 0) return;
    pfs_image *img = op->img;
    glBindTexture(GL_TEXTURE_2D, img->tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, img->w);
    glTexSubImage2D(GL_TEXTURE_2D, 0, op->x0, op->y0, op->x1 - op->x0 + 1, op->y1 - op->y0 + 1,
                    GL_RGBA, GL_UNSIGNED_BYTE, op->px + ((size_t)op->y0 * img->w + op->x0) * 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
}

/* Destination span [lo, hi) of a shape covering [a, b): clipped to the
 * image, or for repeating images limited to one tile width so no pixel
 * is painted twice. */
static void span(float a, float b, int n, int rep, int *lo, int *hi)
{
    *lo = (int)floorf(a); *hi = (int)ceilf(b);
    if (!rep) {
        if (*lo < 0) *lo = 0;
        if (*hi > n) *hi = n;
    } else if (*hi - *lo > n) {
        *lo = (int)floorf((a + b) * 0.5f - n * 0.5f);
        *hi = *lo + n;
    }
}

void pfs_image_paint_circle(pfs_image *img, float x, float y, float radius, uint32_t rgba)
{
    paint_op op;
    if (!img || !(radius > 0) || (rgba & 0xFF) == 0 || !paint_begin(&op, img)) return;
    unsigned r = rgba >> 24, g = (rgba >> 16) & 0xFF, b = (rgba >> 8) & 0xFF, a = rgba & 0xFF;
    float r2 = radius * radius;
    int i0, i1, j0, j1;
    span(x - radius, x + radius, img->w, op.rep, &i0, &i1);
    span(y - radius, y + radius, img->h, op.rep, &j0, &j1);
    for (int j = j0; j < j1; j++) {
        float dy = j + 0.5f - y;
        for (int i = i0; i < i1; i++) {
            float dx = i + 0.5f - x;
            if (dx * dx + dy * dy > r2) continue;      /* pixel centre outside */
            uint8_t *d = paint_at(&op, i, j);
            if (d) blend(d, r, g, b, a);
        }
    }
    paint_end(&op);
}

void pfs_image_paint_sprite(pfs_image *img, const pfs_sprite *s, float x, float y)
{
    if (!img || !s || !s->frames || s->frame < 0 || s->frame >= s->frame_count) return;
    const pfs_frame *f = &s->frames[s->frame];
    float sc = s->scale;
    if (!f->image || f->w <= 0 || f->h <= 0 || !(sc > 0) || !(s->alpha > 0)) return;
    const uint8_t *spx = image_pixels(f->image);
    if (!spx) return;
    /* Copy the frame out first: the source may be the image being painted. */
    uint8_t *src = malloc((size_t)f->w * f->h * 4);
    if (!src) return;
    for (int j = 0; j < f->h; j++) {
        int sy = f->y + j;
        for (int i = 0; i < f->w; i++) {
            int sx = f->x + i;
            uint8_t *o = src + ((size_t)j * f->w + i) * 4;
            if (sx < 0 || sy < 0 || sx >= f->image->w || sy >= f->image->h) { o[3] = 0; continue; }
            memcpy(o, spx + ((size_t)sy * f->image->w + sx) * 4, 4);
        }
    }

    paint_op op;
    if (!paint_begin(&op, img)) { free(src); return; }
    /* Placement exactly as the renderer draws the sprite. */
    float hx = s->flip_x ? (f->w - f->hot_x) : f->hot_x;
    float hy = s->flip_y ? (f->h - f->hot_y) : f->hot_y;
    float x0 = x - hx * sc, y0 = y - hy * sc;
    float tr = ((s->tint >> 16) & 0xFF) / 255.0f, tg = ((s->tint >> 8) & 0xFF) / 255.0f,
          tb = (s->tint & 0xFF) / 255.0f, ta = s->alpha > 1 ? 1.0f : s->alpha;
    int i0, i1, j0, j1;
    span(x0, x0 + f->w * sc, img->w, op.rep, &i0, &i1);
    span(y0, y0 + f->h * sc, img->h, op.rep, &j0, &j1);
    for (int j = j0; j < j1; j++) {
        int v = (int)floorf((j + 0.5f - y0) / sc);      /* nearest source row */
        if (v < 0 || v >= f->h) continue;
        if (s->flip_y) v = f->h - 1 - v;
        for (int i = i0; i < i1; i++) {
            int u = (int)floorf((i + 0.5f - x0) / sc);
            if (u < 0 || u >= f->w) continue;
            if (s->flip_x) u = f->w - 1 - u;
            const uint8_t *p = src + ((size_t)v * f->w + u) * 4;
            unsigned a = (unsigned)(p[3] * ta + 0.5f);
            if (a == 0) continue;
            uint8_t *d = paint_at(&op, i, j);
            if (d) blend(d, (unsigned)(p[0] * tr + 0.5f), (unsigned)(p[1] * tg + 0.5f),
                         (unsigned)(p[2] * tb + 0.5f), a);
        }
    }
    paint_end(&op);
    free(src);
}

uint32_t pfs_image_pixel(pfs_image *img, int x, int y)
{
    if (!img) return 0;
    if (img->flags & PFS_IMAGE_REPEAT) { x = wrap(x, img->w); y = wrap(y, img->h); }
    else if (x < 0 || y < 0 || x >= img->w || y >= img->h) return 0;
    const uint8_t *px = image_pixels(img);
    if (!px) return 0;
    const uint8_t *p = px + ((size_t)y * img->w + x) * 4;
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

int pfs_layer_image_point(const pfs_layer *l, float wx, float wy, float *ix, float *iy)
{
    if (!l || !l->image || (l->kind != PFS_LAYER_BACKGROUND && l->kind != PFS_LAYER_EFFECT))
        return 0;
    /* Same placement as the renderer: the image's top-left is offset by
     * the parallax shift of the plane point under the screen centre. */
    float pz = l->z * PFS_LAYER_DEPTH, fx, fy;
    if (!camera_plane_point(0, 0, pz, &fx, &fy)) { fx = G.camera.x; fy = G.camera.y; }
    float tlx = fx - G.cfg.virtual_width * 0.5f, tly = fy - G.cfg.virtual_height * 0.5f;
    *ix = wx - (l->offset_x + tlx * (1.0f - l->scroll_x));
    *iy = wy - (l->offset_y + tly * (1.0f - l->scroll_y));
    return 1;
}

void pfs_layer_paint_circle(pfs_layer *l, float wx, float wy, float radius, uint32_t rgba)
{
    float ix, iy;
    if (pfs_layer_image_point(l, wx, wy, &ix, &iy))
        pfs_image_paint_circle(l->image, ix, iy, radius, rgba);
}

void pfs_layer_paint_sprite(pfs_layer *l, const pfs_sprite *s)
{
    float ix, iy;
    if (s && pfs_layer_image_point(l, s->x, s->y, &ix, &iy))
        pfs_image_paint_sprite(l->image, s, ix, iy);
}

/* ---------------------------------------------------------------- */

pfs_canvas *pfs_canvas_new(int w, int h)
{
    pfs_canvas *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->w = w; c->h = h;
    c->px = calloc((size_t)w * h, 4);
    if (!c->px) { free(c); return NULL; }
    return c;
}

void pfs_canvas_free(pfs_canvas *c)
{
    if (!c) return;
    free(c->px);
    free(c);
}

void pfs_canvas_set(pfs_canvas *c, int x, int y, uint32_t rgb, uint8_t a)
{
    if (!c || x < 0 || y < 0 || x >= c->w || y >= c->h) return;
    uint8_t *p = c->px + ((size_t)y * c->w + x) * 4;
    p[0] = (rgb >> 16) & 0xFF; p[1] = (rgb >> 8) & 0xFF; p[2] = rgb & 0xFF; p[3] = a;
}

void pfs_canvas_fill(pfs_canvas *c, int x, int y, int w, int h, uint32_t rgb, uint8_t a)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) pfs_canvas_set(c, i, j, rgb, a);
}

void pfs_canvas_art(pfs_canvas *c, int x, int y, const char *const *rows, int count,
                    const pfs_palette_entry *pal, int pal_count)
{
    for (int j = 0; j < count; j++) {
        const char *r = rows[j];
        for (int i = 0; r[i]; i++) {
            char ch = r[i];
            if (ch == '.' || ch == ' ') continue;
            for (int k = 0; k < pal_count; k++)
                if (pal[k].ch == ch) {
                    pfs_canvas_set(c, x + i, y + j, pal[k].rgb, pal[k].alpha ? pal[k].alpha : 255);
                    break;
                }
        }
    }
}

pfs_image *pfs_canvas_to_image(const pfs_canvas *c, int flags)
{
    return c ? pfs_image_create(c->w, c->h, c->px, flags) : NULL;
}
