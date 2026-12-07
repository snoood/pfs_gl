/*
 * pfs_internal.h - engine-private state shared between the src/ modules.
 * Nothing here is part of the public API.
 */
#ifndef PFS_INTERNAL_H
#define PFS_INTERNAL_H

#include "pfs/pfs.h"
#include "pfs_gl.h"


struct pfs_image {
    GLuint tex;
    int w, h, flags;
    uint8_t *px;               /* CPU copy (RGBA), read back on first paint */
    struct pfs_image *next;    /* engine-wide list for cleanup */
};

typedef struct pfs_text_cmd {
    float x, y, scale;
    uint32_t color;
    int start, len;            /* range in G.text_chars */
} pfs_text_cmd;

typedef struct pfs_font_glyph {
    pfs_image *image;          /* NULL = not defined */
    int x, y, w;
} pfs_font_glyph;

typedef struct pfs_font {
    int height;                /* 0 = font not defined */
    pfs_font_glyph g[256];
} pfs_font;

typedef struct pfs_font_cmd {
    pfs_layer *layer;          /* NULL = above all UI layers */
    int font;                  /* -1 = dropped (its layer was freed) */
    float x, y;
    int start, len;            /* range in G.font_chars */
} pfs_font_cmd;

typedef struct pfs_engine {
    pfs_config cfg;
    int running;
    double start_time;
    uint64_t frames;
    float fps;

    /* input */
    uint8_t keys[PFS_KEY_COUNT], keys_prev[PFS_KEY_COUNT];
    uint8_t btn[PFS_BTN_COUNT], btn_prev[PFS_BTN_COUNT];
    float axes[PFS_AXIS_COUNT];      /* this frame's pad axes, dead zone applied */
    float pad_deadzone;

    /* scene */
    pfs_layer **layers;
    int layer_count, layer_cap;
    pfs_camera camera;
    pfs_observer observer;
    pfs_light lights[PFS_MAX_LIGHTS];
    uint8_t light_used[PFS_MAX_LIGHTS];
    float ambient[3];
    float bright_scene, bright_ui;   /* brightness multipliers, 1 = normal */
    pfs_image *images;

    /* screen effects */
    float flash_rgb[3], flash_strength, flash_time, flash_dur;
    float shake_px, shake_time, shake_dur;
    float shake_x, shake_y;    /* current offset in virtual pixels */

    /* debug text queue (reset each frame) */
    pfs_text_cmd *text_cmds;
    int text_count, text_cap;
    char *text_chars;
    int text_len, text_chars_cap;

    /* image fonts and their per-frame text queue (reset each frame) */
    pfs_font fonts[PFS_MAX_FONTS];
    pfs_font_cmd *font_cmds;
    int font_count, font_cap;
    char *font_chars;
    int font_len, font_chars_cap;

    char screenshot_path[1024];
} pfs_engine;

extern pfs_engine G;

/* platform (pfs_platform_sdl.c) */
int    plat_init(const pfs_config *cfg);
void   plat_shutdown(void);
void   plat_poll(void);        /* pump events, update G.keys / G.btn */
void   plat_swap(void);
void   plat_drawable_size(int *w, int *h);
int    plat_set_fullscreen(int on);   /* 0 ok, -1 failed */
int    plat_fullscreen(void);
const char *plat_pad_name(void);   /* NULL if no gamepad */
double plat_time(void);
void   plat_sleep(double seconds);
/* Read a whole file into malloc'd memory (caller frees). NULL on error. */
void  *plat_read_file(const char *path, size_t *size);
const char *plat_base_path(void);

/* audio (pfs_audio_sdl.c) - failures leave audio silently disabled */
void audio_init(void);
void audio_shutdown(void);
void audio_tick(void);   /* latch sound trigger flags for this frame */

/* renderer (pfs_render.c) */
int  render_init(void);
void render_shutdown(void);
void render_frame(void);

/* scene (pfs_scene.c) */
void scene_init(void);
void scene_tick(float dt);     /* animations, camera clamp */

/* pfs_camera.c. camera_matrix: world -> clip space for the current
 * camera (projection x view, x/y snapped to the pixel grid).
 * camera_plane_point: the world x/y on plane z = pz seen at
 * virtual-screen offset (sx, sy) from the screen centre; returns 0 if
 * that ray never meets the plane (edge-on, or the plane is behind). */
#include "pfs_math.h"
mat4 camera_matrix(void);
/* 1 if the camera sees plane z = pz from behind (layers face +z). Decided
 * from the geometry, not from yaw thresholds, so any yaw/pitch/roll and
 * either projection work. */
int  camera_sees_back(float pz);
int  camera_plane_point(float sx, float sy, float pz, float *wx, float *wy);
void scene_shutdown(void);

/* effects (pfs_fx.c) */
void fx_tick(float dt);

/* text (pfs_text.c) */
void   text_reset(void);
/* image fonts (pfs_font.c) */
void   font_forget_image(const pfs_image *img);
void   font_forget_layer(const pfs_layer *l);
void   font_reset(void);
void   font_shutdown(void);
GLuint text_build_atlas(int *w, int *h);
int    text_glyph(unsigned char ch, int *sx, int *sy);

/* packs (pfs_pack.c) */
void packs_free_all(void);

/* images (pfs_image.c) */
void images_free_all(void);

static inline void pfs_rgb(uint32_t c, float out[3])
{
    out[0] = ((c >> 16) & 0xFF) / 255.0f;
    out[1] = ((c >> 8) & 0xFF) / 255.0f;
    out[2] = (c & 0xFF) / 255.0f;
}

#endif
