/* pfs_image.c - GPU images and the CPU-side canvas used to build them. */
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
    for (pfs_image **p = &G.images; *p; p = &(*p)->next)
        if (*p == img) { *p = img->next; break; }
    glDeleteTextures(1, &img->tex);
    free(img);
}

void images_free_all(void)
{
    while (G.images) pfs_image_free(G.images);
}

int pfs_image_width(const pfs_image *img)  { return img ? img->w : 0; }
int pfs_image_height(const pfs_image *img) { return img ? img->h : 0; }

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
