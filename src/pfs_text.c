/* pfs_text.c - built-in debug font: atlas creation and the per-frame
 * text queue. Drawing happens in pfs_render.c (present pass). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pfs_internal.h"
#include "pfs_debug_font.h"

#define ATLAS_COLS 16

/* Builds a 128x96 white-on-transparent texture: 16 columns x 6 rows. */
GLuint text_build_atlas(int *out_w, int *out_h)
{
    int n = PFS_FONT_LAST - PFS_FONT_FIRST + 1;
    int rows = (n + ATLAS_COLS - 1) / ATLAS_COLS;
    int w = ATLAS_COLS * PFS_FONT_CW, h = rows * PFS_FONT_CH;
    uint8_t *px = calloc((size_t)w * h, 4);
    if (!px) return 0;
    for (int g = 0; g < n; g++) {
        int ox = (g % ATLAS_COLS) * PFS_FONT_CW, oy = (g / ATLAS_COLS) * PFS_FONT_CH;
        for (int y = 0; y < PFS_FONT_CH; y++)
            for (int x = 0; x < PFS_FONT_CW; x++) {
                uint8_t *p = px + ((size_t)(oy + y) * w + ox + x) * 4;
                p[0] = p[1] = p[2] = 255;
                p[3] = pfs_debug_font[g][y * PFS_FONT_CW + x];
            }
    }
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    free(px);
    *out_w = w; *out_h = h;
    return tex;
}

/* Source rect of a glyph in the atlas; returns 0 for unprintable chars. */
int text_glyph(unsigned char ch, int *sx, int *sy)
{
    if (ch < PFS_FONT_FIRST || ch > PFS_FONT_LAST) ch = '?';
    int g = ch - PFS_FONT_FIRST;
    *sx = (g % ATLAS_COLS) * PFS_FONT_CW;
    *sy = (g / ATLAS_COLS) * PFS_FONT_CH;
    return ch != ' ';
}

void pfs_debug_text(float x, float y, uint32_t color, float scale, const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    if (n >= (int)sizeof buf) n = sizeof buf - 1;

    if (G.text_count == G.text_cap) {
        int cap = G.text_cap ? G.text_cap * 2 : 32;
        pfs_text_cmd *c = realloc(G.text_cmds, sizeof *c * cap);
        if (!c) return;
        G.text_cmds = c; G.text_cap = cap;
    }
    if (G.text_len + n > G.text_chars_cap) {
        int cap = G.text_chars_cap ? G.text_chars_cap : 1024;
        while (cap < G.text_len + n) cap *= 2;
        char *c = realloc(G.text_chars, cap);
        if (!c) return;
        G.text_chars = c; G.text_chars_cap = cap;
    }
    memcpy(G.text_chars + G.text_len, buf, n);
    pfs_text_cmd *cmd = &G.text_cmds[G.text_count++];
    cmd->x = x; cmd->y = y; cmd->scale = scale; cmd->color = color;
    cmd->start = G.text_len; cmd->len = n;
    G.text_len += n;
}

void text_reset(void)
{
    G.text_count = 0;
    G.text_len = 0;
}
