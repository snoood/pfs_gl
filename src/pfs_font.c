/* pfs_font.c - image fonts (characters cut from images) and the per-frame
 * queue of text written with them. Drawing happens in pfs_render.c, in the
 * UI pass, after the sprites of the layer each text was written to. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pfs_internal.h"

int pfs_font_define(int font, int height, const pfs_glyph *glyphs, int count)
{
    if (font >= 0 && font < PFS_MAX_FONTS && count == 0) {   /* clear */
        memset(&G.fonts[font], 0, sizeof G.fonts[font]);
        return 0;
    }
    if (font < 0 || font >= PFS_MAX_FONTS || height <= 0 || count < 0 || !glyphs) {
        fprintf(stderr, "pfs: pfs_font_define: bad font %d or height %d\n", font, height);
        return -1;
    }
    pfs_font *f = &G.fonts[font];
    memset(f, 0, sizeof *f);
    f->height = height;
    int defined = 0;
    for (int i = 0; i < count; i++) {
        const pfs_glyph *g = &glyphs[i];
        if (!g->image || g->w <= 0 || g->x < 0 || g->y < 0 ||
            g->x + g->w > g->image->w || g->y + height > g->image->h) {
            fprintf(stderr, "pfs: font %d: character '%c' skipped (no image, or rectangle "
                    "%d,%d %dx%d outside it)\n", font, g->ch, g->x, g->y, g->w, height);
            continue;
        }
        pfs_font_glyph *d = &f->g[(unsigned char)g->ch];
        if (!d->image) defined++;
        d->image = g->image; d->x = g->x; d->y = g->y; d->w = g->w;
    }
    if (!defined) f->height = 0;
    return defined;
}

int pfs_font_height(int font)
{
    return font >= 0 && font < PFS_MAX_FONTS ? G.fonts[font].height : 0;
}

int pfs_font_width(int font, const char *text)
{
    if (font < 0 || font >= PFS_MAX_FONTS || !text || !G.fonts[font].height) return 0;
    const pfs_font *f = &G.fonts[font];
    int w = 0, line = 0;
    for (const unsigned char *c = (const unsigned char *)text; *c; c++) {
        if (*c == '\n' || *c == '\r') {
            if (*c == '\r' && c[1] == '\n') c++;
            line = 0;
            continue;
        }
        if (f->g[*c].image) line += f->g[*c].w;
        if (line > w) w = line;
    }
    return w;
}

int pfs_font_write(pfs_layer *layer, int font, float x, float y, const char *text)
{
    if (font < 0 || font >= PFS_MAX_FONTS || !text || !G.fonts[font].height) return 0;
    if (layer && layer->kind != PFS_LAYER_UI) {
        fprintf(stderr, "pfs: pfs_font_write needs a UI layer (or NULL)\n");
        return 0;
    }
    int n = (int)strlen(text);
    if (n == 0) return 0;
    if (G.font_count == G.font_cap) {
        int cap = G.font_cap ? G.font_cap * 2 : 32;
        pfs_font_cmd *c = realloc(G.font_cmds, sizeof *c * cap);
        if (!c) return 0;
        G.font_cmds = c; G.font_cap = cap;
    }
    if (G.font_len + n > G.font_chars_cap) {
        int cap = G.font_chars_cap ? G.font_chars_cap : 1024;
        while (cap < G.font_len + n) cap *= 2;
        char *c = realloc(G.font_chars, cap);
        if (!c) return 0;
        G.font_chars = c; G.font_chars_cap = cap;
    }
    memcpy(G.font_chars + G.font_len, text, n);
    pfs_font_cmd *cmd = &G.font_cmds[G.font_count++];
    cmd->layer = layer; cmd->font = font; cmd->x = x; cmd->y = y;
    cmd->start = G.font_len; cmd->len = n;
    G.font_len += n;
    return pfs_font_width(font, text);
}

int pfs_font_writef(pfs_layer *layer, int font, float x, float y, const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0) return 0;
    return pfs_font_write(layer, font, x, y, buf);
}

void font_forget_image(const pfs_image *img)
{
    for (int f = 0; f < PFS_MAX_FONTS; f++)
        for (int c = 0; c < 256; c++)
            if (G.fonts[f].g[c].image == img) G.fonts[f].g[c].image = NULL;
}

void font_forget_layer(const pfs_layer *l)
{
    for (int i = 0; i < G.font_count; i++)
        if (G.font_cmds[i].layer == l) G.font_cmds[i].font = -1;
}

void font_reset(void)
{
    G.font_count = 0;
    G.font_len = 0;
}

void font_shutdown(void)
{
    free(G.font_cmds);
    free(G.font_chars);
    G.font_cmds = NULL; G.font_chars = NULL;
    G.font_count = G.font_cap = G.font_len = G.font_chars_cap = 0;
    memset(G.fonts, 0, sizeof G.fonts);
}
