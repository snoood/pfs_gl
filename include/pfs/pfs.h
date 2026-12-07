/*
 * pfs.h - public API of the pfs_gl sprite engine.
 *
 * A small C engine that draws 16-bit-console-style scenes with OpenGL:
 * flat images placed on depth planes, viewed through an orthographic
 * camera. See docs/ENGINE.md for the full guide.
 *
 * Conventions
 *   - Scene ("world") coordinates are pixels, origin top-left, +y down.
 *   - UI coordinates are virtual-screen pixels, origin top-left.
 *   - Colours are 0xRRGGBB integers; alpha is a separate 0..1 float.
 *   - Everything the engine creates is owned by the engine and freed by
 *     pfs_run() on exit (or earlier by the matching *_free call).
 */
#ifndef PFS_H
#define PFS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Lifecycle                                                           */
/* ------------------------------------------------------------------ */

typedef struct pfs_config {
    const char *title;
    int virtual_width;   /* internal resolution the scene is drawn at   */
    int virtual_height;  /* (scaled up to the window with crisp pixels) */
    int window_scale;    /* initial window size = virtual size * scale  */
    int target_fps;      /* logic + frame rate, e.g. 60                 */
    int vsync;           /* 1 = request vsync                           */
    uint32_t clear_color;/* colour behind everything (0xRRGGBB)         */
    int fullscreen;      /* 1 = start full screen (default 0)           */
} pfs_config;

typedef struct pfs_callbacks {
    /* Called once after the window + GL exist. Load/create assets and
     * build the scene here. Return 0 for success, non-zero to abort. */
    int  (*init)(void *user);
    /* Called once per frame with a fixed timestep (1 / target_fps).
     * Read input, move things, trigger effects. Call pfs_quit() to exit. */
    void (*update)(void *user, float dt);
    /* Called once before the engine tears down (assets still valid). */
    void (*shutdown)(void *user);
} pfs_callbacks;

/* Fill a config with sensible defaults (320x240 4:3 @ x3, 60 fps, vsync,
 * windowed). */
pfs_config pfs_default_config(void);

/* Initialise, run the main loop until pfs_quit() / window close, clean up.
 * Returns 0 on a clean exit. */
int  pfs_run(const pfs_config *cfg, const pfs_callbacks *cb, void *user);
void pfs_quit(void);

double   pfs_time(void);        /* seconds since pfs_run started       */
uint64_t pfs_frame_count(void); /* frames rendered so far              */
float    pfs_fps(void);         /* measured frames per second          */
void     pfs_window_size(int *w, int *h); /* drawable size in pixels  */

/* Full screen is "borderless desktop" full screen: the window covers the
 * monitor it's on at the desktop's own resolution (no video mode change,
 * so switching is instant and safe). The game is still drawn at the
 * virtual resolution and scaled by the largest whole number that fits,
 * with black bars around it. The mouse cursor is hidden while full
 * screen. Switching back restores the previous window size. The engine
 * doesn't bind a key for this: e.g. call pfs_toggle_fullscreen() on F11
 * or Alt+Enter. pfs_set_fullscreen returns 0, or -1 if it failed. */
int      pfs_set_fullscreen(int on);
int      pfs_fullscreen(void);           /* 1 if full screen now       */
int      pfs_toggle_fullscreen(void);    /* returns the new state      */

/* Directory containing the executable, with a trailing separator
 * ("" if unknown). Use it to find packs shipped next to the game. */
const char *pfs_base_path(void);

/* ------------------------------------------------------------------ */
/* Input                                                               */
/* ------------------------------------------------------------------ */

/* Virtual "console pad" buttons, fed by keyboard and the first gamepad.
 * Face buttons are named by position, Xbox style (A bottom, B right,
 * X left, Y top), whatever the pad prints on them.
 *   Keyboard: arrows/WASD, Z/J = A, X/K = B, L = X, I = Y,
 *             Enter = START, Tab = SELECT (shoulders, triggers and stick
 *             clicks are gamepad only)
 *   Gamepad:  d-pad / left stick, A, B, X, Y, LB/RB, LT/RT (pressed past
 *             half way), left/right stick click, Start, Back */
typedef enum pfs_button {
    PFS_BTN_UP, PFS_BTN_DOWN, PFS_BTN_LEFT, PFS_BTN_RIGHT,
    PFS_BTN_A, PFS_BTN_B, PFS_BTN_START, PFS_BTN_SELECT,
    PFS_BTN_X, PFS_BTN_Y,               /* left / top face buttons       */
    PFS_BTN_L, PFS_BTN_R,               /* shoulder buttons (LB / RB)    */
    PFS_BTN_L2, PFS_BTN_R2,             /* triggers (LT / RT) as buttons */
    PFS_BTN_L3, PFS_BTN_R3,             /* stick clicks                  */
    PFS_BTN_COUNT
} pfs_button;

int pfs_button_down(pfs_button b);     /* held this frame              */
int pfs_button_pressed(pfs_button b);  /* went down this frame         */

/* Analog values from the gamepad (0 with no gamepad; the keyboard has no
 * analog input, use the buttons for that). Sticks are -1..1, +x right and
 * +y down (screen direction), with a round dead zone: inside it the stick
 * reads 0, beyond it values rise smoothly from 0 to 1 at the rim, and the
 * stick's length never exceeds 1. Triggers are 0 (released) .. 1. */
typedef enum pfs_axis {
    PFS_AXIS_LEFT_X, PFS_AXIS_LEFT_Y,
    PFS_AXIS_RIGHT_X, PFS_AXIS_RIGHT_Y,
    PFS_AXIS_L2, PFS_AXIS_R2,
    PFS_AXIS_COUNT
} pfs_axis;

float pfs_pad_axis(pfs_axis a);
/* Stick dead zone as a fraction of full tilt, 0..0.9 (default 0.2). */
void  pfs_pad_set_deadzone(float dz);
float pfs_pad_deadzone(void);
/* 1 if a gamepad is in use, and its name ("" if none). */
int         pfs_pad_connected(void);
const char *pfs_pad_name(void);

/* Raw keys use USB-HID scancodes (layout independent), same values as
 * SDL scancodes. A few common ones are named here. */
enum {
    PFS_KEY_A = 4, PFS_KEY_B, PFS_KEY_C, PFS_KEY_D, PFS_KEY_E, PFS_KEY_F,
    PFS_KEY_G, PFS_KEY_H, PFS_KEY_I, PFS_KEY_J, PFS_KEY_K, PFS_KEY_L,
    PFS_KEY_M, PFS_KEY_N, PFS_KEY_O, PFS_KEY_P, PFS_KEY_Q, PFS_KEY_R,
    PFS_KEY_S, PFS_KEY_T, PFS_KEY_U, PFS_KEY_V, PFS_KEY_W, PFS_KEY_X,
    PFS_KEY_Y, PFS_KEY_Z,
    PFS_KEY_1 = 30, PFS_KEY_2, PFS_KEY_3, PFS_KEY_4, PFS_KEY_5,
    PFS_KEY_6, PFS_KEY_7, PFS_KEY_8, PFS_KEY_9, PFS_KEY_0,
    PFS_KEY_RETURN = 40, PFS_KEY_ESCAPE = 41, PFS_KEY_BACKSPACE = 42,
    PFS_KEY_TAB = 43, PFS_KEY_SPACE = 44, PFS_KEY_MINUS = 45,
    PFS_KEY_EQUALS = 46, PFS_KEY_LEFTBRACKET = 47, PFS_KEY_RIGHTBRACKET = 48,
    PFS_KEY_F1 = 58, PFS_KEY_F2, PFS_KEY_F3, PFS_KEY_F4, PFS_KEY_F5,
    PFS_KEY_F6, PFS_KEY_F7, PFS_KEY_F8, PFS_KEY_F9, PFS_KEY_F10,
    PFS_KEY_F11, PFS_KEY_F12,
    PFS_KEY_RIGHT = 79, PFS_KEY_LEFT = 80, PFS_KEY_DOWN = 81, PFS_KEY_UP = 82,
    PFS_KEY_LCTRL = 224, PFS_KEY_LSHIFT = 225, PFS_KEY_LALT = 226,
    PFS_KEY_RCTRL = 228, PFS_KEY_RSHIFT = 229, PFS_KEY_RALT = 230,
    PFS_KEY_COUNT = 512
};

int pfs_key_down(int scancode);
int pfs_key_pressed(int scancode);

/* ------------------------------------------------------------------ */
/* Images                                                              */
/* ------------------------------------------------------------------ */

typedef struct pfs_image pfs_image;   /* opaque GPU texture */

enum {
    PFS_IMAGE_REPEAT = 1 << 0,  /* wrap (for tiling background layers) */
    PFS_IMAGE_SMOOTH = 1 << 1   /* bilinear filtering (default: crisp) */
};

pfs_image *pfs_image_create(int w, int h, const uint8_t *rgba, int flags);
/* Decode a PNG / BMP / TGA file or in-memory file image. */
pfs_image *pfs_image_load(const char *path, int flags);
pfs_image *pfs_image_load_memory(const void *data, size_t size, int flags);
void       pfs_image_free(pfs_image *img);
int        pfs_image_width(const pfs_image *img);
int        pfs_image_height(const pfs_image *img);

/* Painting: blend a filled circle into an image. The change is permanent
 * for the life of the image (until pfs_image_free, or its pack is freed)
 * and shows everywhere the image is used. x, y is the centre in image
 * pixels (0,0 = top-left corner of the image); a pixel is painted when its
 * centre is within radius. rgba is 0xRRGGBBAA: AA = 0xFF covers, lower
 * alpha blends over what is there. Images loaded with PFS_IMAGE_REPEAT
 * wrap, so a circle over an edge continues on the opposite edge.
 * The first paint on an image reads it back from the GPU once (it then
 * keeps a CPU copy of w*h*4 bytes); each paint uploads only the pixels
 * it changed. */
void       pfs_image_paint_circle(pfs_image *img, float x, float y, float radius,
                                  uint32_t rgba);
/* Stamp a sprite into an image: its current frame, flip, scale, tint and
 * alpha, drawn exactly as the renderer would, with the frame's hotspot at
 * image pixel x, y. Same blending, wrapping and persistence as
 * pfs_image_paint_circle. Layer tint/alpha and lighting are not included
 * (a lit target layer is lit anyway). `visible` is ignored, so a hidden
 * sprite works as a stamp. The source image is read back once too. */
struct pfs_sprite;
void       pfs_image_paint_sprite(pfs_image *img, const struct pfs_sprite *s,
                                  float x, float y);
/* Read one pixel as 0xRRGGBBAA (0 outside a non-repeating image). */
uint32_t   pfs_image_pixel(pfs_image *img, int x, int y);

/* Canvas: a CPU-side RGBA buffer for building images in code (procedural
 * art, pixel art from strings) before uploading with pfs_canvas_to_image.
 * File / asset-pack loading will sit alongside this later. */
typedef struct pfs_canvas {
    int w, h;
    uint8_t *px;   /* w*h*4 bytes, RGBA, row-major, top row first */
} pfs_canvas;

/* Palette entry for pixel art: a character and the colour it stands for.
 * Characters not in the palette (and ' ' or '.') are transparent. */
typedef struct pfs_palette_entry {
    char     ch;
    uint32_t rgb;     /* 0xRRGGBB */
    uint8_t  alpha;   /* 0..255; 0 is treated as 255 for convenience */
} pfs_palette_entry;

pfs_canvas *pfs_canvas_new(int w, int h);
void        pfs_canvas_free(pfs_canvas *c);
void        pfs_canvas_set(pfs_canvas *c, int x, int y, uint32_t rgb, uint8_t a);
void        pfs_canvas_fill(pfs_canvas *c, int x, int y, int w, int h,
                            uint32_t rgb, uint8_t a);
/* Draw pixel art. rows is an array of `count` strings, one per row. */
void        pfs_canvas_art(pfs_canvas *c, int x, int y,
                           const char *const *rows, int count,
                           const pfs_palette_entry *pal, int pal_count);
pfs_image  *pfs_canvas_to_image(const pfs_canvas *c, int flags);

/* ------------------------------------------------------------------ */
/* Frames, sprites and layers                                          */
/* ------------------------------------------------------------------ */

/* A rectangle on an image plus the hotspot (pivot) inside that rectangle.
 * When drawn, the frame's hotspot is placed at the sprite's position. */
typedef struct pfs_frame {
    pfs_image *image;
    int x, y, w, h;     /* source rectangle on the image   */
    int hot_x, hot_y;   /* hotspot relative to the rect     */
} pfs_frame;

typedef struct pfs_rect { float x, y, w, h; } pfs_rect;

typedef struct pfs_layer pfs_layer;

typedef struct pfs_sprite {
    /* Placement */
    float x, y;            /* position of the hotspot on the playfield
                              (screen pixels for UI layers)            */
    int   width, height;   /* logical size: the collision box          */
    int   hot_x, hot_y;    /* hotspot within the collision box         */

    /* Appearance */
    const pfs_frame *frames;  /* frame table (not owned)               */
    int   frame_count;
    int   frame;              /* current frame index                   */
    int   visible;
    int   flip_x, flip_y;
    float alpha;              /* 0..1 multiplied into texture alpha    */
    uint32_t tint;            /* 0xRRGGBB multiplied into colour       */
    float scale;              /* 1 = native size                       */

    /* Simple animation: cycles frames [anim_first, anim_first+anim_count)
     * at anim_fps. anim_fps <= 0 disables (set .frame yourself). */
    int   anim_first, anim_count;
    float anim_fps, anim_time;

    void *user;               /* free for game use                     */
    pfs_layer *layer;         /* owning layer (read only)              */
    pfs_frame image_frame;    /* internal: the frame of a pfs_ui_image */
} pfs_sprite;

typedef enum pfs_layer_kind {
    PFS_LAYER_BACKGROUND,   /* one image, offset + parallax, lit        */
    PFS_LAYER_SPRITES,      /* list of sprites in world space, lit      */
    PFS_LAYER_EFFECT,       /* like background, drawn after lighting    */
    PFS_LAYER_UI            /* sprites in screen space, unlit, on top   */
} pfs_layer_kind;

enum {
    PFS_REPEAT_X = 1 << 0,
    PFS_REPEAT_Y = 1 << 1,
    PFS_SORT_Y   = 1 << 2   /* sprite layer: draw lower-on-screen last */
};

struct pfs_layer {
    pfs_layer_kind kind;
    int   z;               /* draw order within its group; higher = nearer */
    int   visible;
    float alpha;           /* 0..1 whole-layer opacity                    */
    uint32_t tint;         /* 0xRRGGBB                                    */
    int   flags;           /* PFS_REPEAT_X/Y, PFS_SORT_Y                  */

    /* Background / effect layers */
    pfs_image *image;
    float offset_x, offset_y;  /* where the image's top-left sits        */
    /* Scroll multiplier per axis (default 1): how fast the layer scrolls
     * relative to the camera. 1 = normal (moves with the world),
     * 2 = double speed, 0.5 = half speed (distant parallax),
     * 0 = doesn't scroll (fixed to the screen). Negative reverses. */
    float scroll_x, scroll_y;

    /* Sprite / UI layers (managed via pfs_sprite_new/free) */
    pfs_sprite **sprites;
    int sprite_count, sprite_cap;
};

pfs_layer *pfs_layer_background(int z, pfs_image *img, int flags);
pfs_layer *pfs_layer_effect(int z, pfs_image *img, int flags);
pfs_layer *pfs_layer_sprites(int z, int flags);
pfs_layer *pfs_layer_ui(int z);
void       pfs_layer_free(pfs_layer *layer);
/* Background / effect layers: paint a circle into the layer's image at a
 * world x/y on the layer's plane, i.e. where that point is drawn right now
 * (the same coordinates as sprites on the layer; parallax and offset are
 * accounted for using the current camera). Same rules as
 * pfs_image_paint_circle; it changes the image itself, so every layer
 * using that image shows the paint. */
void       pfs_layer_paint_circle(pfs_layer *layer, float x, float y, float radius,
                                  uint32_t rgba);
/* World x/y on the layer's plane -> pixel coordinates in its image.
 * Returns 0 if the layer has no image or is a sprite / UI layer. */
int        pfs_layer_image_point(const pfs_layer *layer, float x, float y,
                                 float *ix, float *iy);
/* Stamp a sprite into a background / effect layer's image where the
 * sprite's own x/y falls on that layer's plane (see
 * pfs_image_paint_sprite). The sprite can be on any layer, or none. */
void       pfs_layer_paint_sprite(pfs_layer *layer, const pfs_sprite *s);

/* Create a sprite on a sprite/UI layer. Size/hotspot default to frame 0. */
pfs_sprite *pfs_sprite_new(pfs_layer *layer, const pfs_frame *frames, int count);
void        pfs_sprite_free(pfs_sprite *s);
void        pfs_sprite_play(pfs_sprite *s, int first, int count, float fps);
pfs_rect    pfs_sprite_box(const pfs_sprite *s);   /* collision box */
int         pfs_sprite_overlap(const pfs_sprite *a, const pfs_sprite *b);

/* ------------------------------------------------------------------ */
/* UI images and image fonts                                           */
/* ------------------------------------------------------------------ */

/* A whole image as a sprite, top-left at x, y (screen pixels on a UI
 * layer; also works on a world sprite layer). No hotspot, no frames to
 * manage: the returned sprite's x, y, visible, alpha, tint and scale work
 * as usual; free it with pfs_sprite_free. Free it before its image. */
pfs_sprite *pfs_ui_image(pfs_layer *layer, pfs_image *img, float x, float y);
/* Swap the image shown by a pfs_ui_image sprite (size follows the image). */
void        pfs_ui_image_set(pfs_sprite *s, pfs_image *img);

/* Image fonts. A font is a table of characters, each a rectangle on an
 * image: top-left x, y and width w; every character in a font has the
 * font's height. The width is also how far the pen moves, so include any
 * spacing in it. Characters are case sensitive; ones the font doesn't
 * define are skipped (not drawn, no space taken), so define ' ' (any
 * empty area of the image, with the width you want) to get spaces. */
#define PFS_MAX_FONTS 16

typedef struct pfs_glyph {
    char       ch;        /* the character (case sensitive)            */
    pfs_image *image;     /* the image it's on                         */
    int        x, y;      /* top-left of the character on the image    */
    int        w;         /* width in pixels (= advance)               */
} pfs_glyph;

/* Define (or replace) font `font` (0..PFS_MAX_FONTS-1) with the given
 * height and characters. A later entry for the same character wins;
 * entries with no image, w <= 0 or a rectangle outside their image are
 * skipped with a warning. Returns the number of characters defined, or
 * -1 for a bad font index or height. count 0 clears the font (height and
 * glyphs are then ignored). The font
 * refers to the images (doesn't copy them). */
int  pfs_font_define(int font, int height, const pfs_glyph *glyphs, int count);
int  pfs_font_height(int font);     /* 0 if the font isn't defined */

/* Write text in a font, top-left of the first character at x, y (UI
 * layer screen pixels). '\n' (or '\r', or "\r\n") starts the next line at
 * x, y + line * height. Drawn this frame only, like pfs_debug_text: call
 * it every frame (in update) while the text should show. It's drawn on
 * `layer` (a UI layer) after that layer's sprites, with the layer's
 * visibility, tint and alpha; layer NULL draws it on top of every UI
 * layer. Returns the width of the widest line in pixels. */
int  pfs_font_write(pfs_layer *layer, int font, float x, float y, const char *text);
/* printf-style version (text up to 1023 characters). */
int  pfs_font_writef(pfs_layer *layer, int font, float x, float y, const char *fmt, ...);
/* Width of the widest line of text in pixels, without drawing it (for
 * centring or right-aligning). Lines: count them yourself * height. */
int  pfs_font_width(int font, const char *text);

/* ------------------------------------------------------------------ */
/* Camera                                                              */
/* ------------------------------------------------------------------ */

/* World units between consecutive layer z values: a layer with z = n
 * lies on the world plane z = n * PFS_LAYER_DEPTH (higher = nearer). */
#define PFS_LAYER_DEPTH 16.0f

/* Default camera height above the z = 0 plane (see pfs_camera_reset_view). */
#define PFS_CAMERA_Z 1024.0f

/* Camera projection modes (pfs_camera.projection). */
typedef enum pfs_projection {
    PFS_ORTHOGRAPHIC = 0,   /* no perspective (default): flat 2D look  */
    PFS_PERSPECTIVE  = 1    /* nearer things look bigger               */
} pfs_projection;

/* The camera sits at (x, y, z) and looks along its view direction. With
 * pitch = yaw = roll = 0 it looks straight down the z axis and (x, y) is
 * the world point at the centre of the screen.
 *
 * Orthographic: z changes nothing on screen; it is only the pivot for
 * pitch/yaw and where pfs_camera_look_at() looks from.
 * Perspective: z is the camera's real distance from the planes. The
 * default field of view is chosen so that, from z = PFS_CAMERA_Z, the
 * z = 0 plane looks exactly as it does orthographically (1:1 at zoom 1);
 * planes with higher layer z are nearer, so look a little bigger and
 * scroll a little faster (automatic parallax). Things at or behind the
 * camera (z >= camera z when looking straight down) are not drawn.
 *
 * Angles are in radians:
 *   yaw   > 0 turns the view towards +x (right)
 *   pitch > 0 tilts the view towards -y (up the screen)
 *   roll  > 0 rotates the picture clockwise                            */
typedef struct pfs_camera {
    float x, y, z;   /* camera position (world units)                  */
    float zoom;      /* 1 = 1 world pixel per virtual pixel; in
                        perspective it narrows the lens instead        */
    float pitch;     /* rotation about the horizontal (x) axis         */
    float yaw;       /* rotation about the vertical (y) axis           */
    float roll;      /* rotation about the view axis                   */
    pfs_projection projection;   /* PFS_ORTHOGRAPHIC (default) or
                                    PFS_PERSPECTIVE                    */
    float fov;       /* perspective only: vertical field of view in
                        radians; 0 = default (see above, ~13 degrees)  */
    /* Optional clamp: if bounds_w > 0, x/y are kept so the straight-on
     * view stays inside it (meant for 2D scrolling; set bounds_w = 0
     * while moving the camera around in 3D).                          */
    float bounds_x, bounds_y, bounds_w, bounds_h;
} pfs_camera;

pfs_camera *pfs_camera_get(void);

/* Put pitch, yaw and roll back to 0 and z back to PFS_CAMERA_Z.
 * x, y, zoom, projection, fov and bounds are left alone. */
void pfs_camera_reset_view(void);

/* Switch between orthographic and perspective; returns the new mode.
 * (Same as setting pfs_camera_get()->projection yourself.) */
pfs_projection pfs_camera_toggle_projection(void);

/* Turn the camera (set pitch and yaw) so it looks at world point
 * (x, y, z) from where it is now; that point then appears at the centre
 * of the screen. Position, zoom and roll are unchanged. For a point on a
 * layer use z = layer->z * PFS_LAYER_DEPTH. Returns 0, or -1 (and changes
 * nothing) if the point is the camera's own position. */
int  pfs_camera_look_at(float x, float y, float z);

/* Where world point (x, y, z) appears on the virtual screen, in virtual
 * pixels from the top-left (handy for putting UI over a sprite).
 * Returns 0, or -1 if the point is at or behind a perspective camera
 * (then it isn't on screen and the outputs are left unchanged). */
int  pfs_camera_project(float x, float y, float z, float *screen_x, float *screen_y);

/* ------------------------------------------------------------------ */
/* Observer (the easter egg)                                           */
/* ------------------------------------------------------------------ */

/* One static image floating PFS_OBSERVER_DISTANCE world units behind the
 * camera (on the plane z = camera z + 1024, i.e. further along +z, the
 * side the camera normally looks from). Looking at the scene normally it
 * is behind the camera and never drawn. It only comes into view when the
 * camera looks at the scene from behind (e.g. spun round past 90 degrees,
 * see "Seen from behind" in docs/ENGINE.md): it is drawn behind the
 * sprites, the right way round for a yaw spin, unlit (scene brightness
 * still applies).
 *
 * x and y are world coordinates of its hotspot; set them in update() like
 * a sprite's. hot_x/hot_y is the hotspot in image pixels. Swap the image
 * at any time, like a background layer's. */
#define PFS_OBSERVER_DISTANCE 1024.0f

typedef struct pfs_observer {
    pfs_image *image;      /* the whole image is shown; NULL = none (default) */
    float x, y;            /* world position of the hotspot                   */
    float hot_x, hot_y;    /* hotspot, in image pixels from the top-left      */
    int   visible;         /* default 1                                       */
} pfs_observer;

/* Set the observer's image and hotspot (x, y and visible are kept) and
 * return it. pfs_observer_get() returns the same object. */
pfs_observer *pfs_observer_set(pfs_image *img, float hot_x, float hot_y);
pfs_observer *pfs_observer_get(void);

/* ------------------------------------------------------------------ */
/* Lighting                                                            */
/* ------------------------------------------------------------------ */

#define PFS_MAX_LIGHTS 32

typedef struct pfs_light {
    float x, y;          /* world position (lights shine straight down) */
    uint32_t color;      /* 0xRRGGBB                                    */
    float intensity;     /* brightness multiplier, ~0..2                */
    float radius;        /* falloff distance in world pixels            */
    int   enabled;
} pfs_light;

/* Ambient light applied to lit layers (background + sprites).
 * color 0xFFFFFF with level 1 = fully lit, i.e. lighting has no effect. */
void       pfs_set_ambient(uint32_t color, float level);
pfs_light *pfs_light_add(float x, float y, uint32_t color, float intensity, float radius);
void       pfs_light_free(pfs_light *l);

/* ------------------------------------------------------------------ */
/* Screen effects                                                      */
/* ------------------------------------------------------------------ */

/* Brightness: every colour drawn is multiplied by it. 1 = normal (the
 * default), 0 = black, values above 1 brighten (bright colours clip to
 * white). Negative values count as 0. There are two levels:
 *   scene - background, sprite and effect layers and the clear colour
 *   ui    - UI layers
 * Set both together for a full-screen fade, e.g. each frame of a fade
 * to black: pfs_set_brightness(1 - t / duration). Flash, shake and
 * debug text are not affected. */
void  pfs_set_scene_brightness(float level);
void  pfs_set_ui_brightness(float level);
void  pfs_set_brightness(float level);       /* both at once */
float pfs_scene_brightness(void);
float pfs_ui_brightness(void);

void pfs_fx_flash(uint32_t color, float strength, float seconds);
void pfs_fx_shake(float pixels, float seconds);

/* ------------------------------------------------------------------ */
/* Debug text                                                          */
/* ------------------------------------------------------------------ */

/* Draw text with the engine's built-in monospace font, in *window* pixels
 * (crisp, unaffected by camera, effects or lighting). Queued for this
 * frame only - call every frame you want it shown. Glyph cell is 8x16
 * before scaling; scale <= 0 picks one that suits the window size. */
void pfs_debug_text(float x, float y, uint32_t color, float scale, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 5, 6)))
#endif
    ;

/* Save the next presented frame to a binary PPM file (for tests/docs). */
void pfs_screenshot(const char *path);

/* ------------------------------------------------------------------ */
/* Master volume                                                       */
/* ------------------------------------------------------------------ */

/* Scales everything you hear (music and sounds), 0..1, default 1 - e.g.
 * the player's volume setting. It is applied after everything else, so
 * it never affects sound trigger flags, pfs_sound_level() or
 * pfs_music_level(): a sound triggers exactly the same at master 0 as at
 * master 1. */
void  pfs_set_master_volume(float volume);
float pfs_master_volume(void);

/* ------------------------------------------------------------------ */
/* Music                                                               */
/* ------------------------------------------------------------------ */

/* One music track plays at a time, at normal speed, streamed (OGG Vorbis
 * is decoded on the fly; WAV is held as PCM). If no audio device is
 * available the calls still work but are silent. */
typedef struct pfs_music pfs_music;

pfs_music *pfs_music_load(const char *path);          /* .ogg or .wav   */
/* From a file image in memory. The data must outlive the track unless
 * copy is non-zero. Packs use this with copy = 0. */
pfs_music *pfs_music_load_memory(const void *data, size_t size, int copy);
void       pfs_music_free(pfs_music *m);              /* stops it first */

void   pfs_music_play(pfs_music *m, int loop);  /* replaces current track,
                                                   starts from the top   */
void   pfs_music_stop(void);
int    pfs_music_playing(void);                 /* 1 while a track plays */
pfs_music *pfs_music_current(void);

void   pfs_music_set_volume(float volume);      /* 0..1 (default 1)      */
float  pfs_music_volume(void);

/* Where we are in the current track (wraps when looping). Position is
 * what the mixer has handed to the sound device. */
double   pfs_music_position(void);              /* seconds               */
uint64_t pfs_music_position_samples(void);      /* sample frames at the
                                                   track's own rate      */
double   pfs_music_length(const pfs_music *m);  /* seconds (NULL = current) */

/* Jump the current track to a new point; it keeps playing from there,
 * from the next mix block (nothing old is left queued). Past the end, a
 * looping track wraps round and a non-looping one ends. Negative = start.
 * No track playing: ignored. */
void     pfs_music_seek(double seconds);
void     pfs_music_seek_samples(uint64_t sample);   /* at the track's own rate */
int      pfs_music_sample_rate(const pfs_music *m); /* Hz (NULL = current) */

/* Loudness of the track's own waveform (peak, 0..1) over the most recent
 * mix block - independent of the volume setting. Basis for the
 * "volume threshold triggers screen effects" feature. */
float  pfs_music_level(void);

/* ------------------------------------------------------------------ */
/* Sound effects                                                       */
/* ------------------------------------------------------------------ */

/* A sound is a short sample (WAV or OGG), decoded into memory when it's
 * loaded. Playing it starts a new instance, so the same sound can
 * overlap itself (up to PFS_SOUND_VOICES instances of all sounds at once;
 * past that the oldest one-shot is cut off to make room). Volume, stop,
 * trigger level and the trigger flag belong to the sound and apply to all
 * its playing instances. Sounds play at normal speed, mixed with the
 * music. If no audio device is available the calls still work but are
 * silent (and flags never trigger). */
typedef struct pfs_sound pfs_sound;

#define PFS_SOUND_VOICES 32

pfs_sound *pfs_sound_load(const char *path);                   /* .wav/.ogg */
pfs_sound *pfs_sound_load_memory(const void *data, size_t size); /* copies   */
void       pfs_sound_free(pfs_sound *s);                       /* stops it  */

/* Start an instance. loop = 1 repeats the whole sample until stopped.
 * Returns 0, or -1 if s is NULL. */
int    pfs_sound_play(pfs_sound *s, int loop);
void   pfs_sound_stop(pfs_sound *s);        /* stop every instance of s */
void   pfs_sound_stop_all(void);            /* stop every sound         */
int    pfs_sound_playing(const pfs_sound *s); /* instances playing now  */

void   pfs_sound_set_volume(pfs_sound *s, float volume); /* 0..1 (default 1),
                                                   applies immediately   */
float  pfs_sound_volume(const pfs_sound *s);

/* Trigger flag. Set a trigger level between 0 and 1 (0 or lower =
 * disabled, the default). Each frame, if any sample value of s played
 * since the previous frame, multiplied by s's volume, reaches the level
 * (|value| x volume >= level, values scaled so full scale = 1, e.g. a
 * 16-bit value / 32768), pfs_sound_triggered(s) returns 1 for that frame.
 * It is cleared again at the start of the next frame. Measured on the
 * sample's own data (before resampling and before mixing with anything
 * else). Note that audio is mixed slightly ahead of being heard (about
 * one or two frames). */
void   pfs_sound_set_trigger(pfs_sound *s, float level);
float  pfs_sound_trigger(const pfs_sound *s);
int    pfs_sound_triggered(const pfs_sound *s);  /* 1 = flag set this frame */
float  pfs_sound_level(const pfs_sound *s);      /* that frame's peak
                                                    (x volume), 0..1      */

double pfs_sound_length(const pfs_sound *s);     /* seconds              */
int    pfs_sound_sample_rate(const pfs_sound *s);/* the file's own rate  */
int    pfs_sound_channels(const pfs_sound *s);   /* 1 mono, 2 stereo     */

/* ------------------------------------------------------------------ */
/* Asset packs                                                         */
/* ------------------------------------------------------------------ */

/* A pack is one file built by tools/pfs_pack from a manifest. It holds
 * images, frame sets, music, sounds and raw data, looked up by name.
 * Loading uploads all images; music streams straight from pack memory.
 * Everything handed out stays owned by the pack until pfs_pack_free. */
typedef struct pfs_pack pfs_pack;

pfs_pack        *pfs_pack_load(const char *path);
/* Same, from a pack already in memory, usually one compiled into the
 * game (pfs_pack <manifest> <out.c>). Nothing is copied: the bytes must
 * stay valid and unchanged until pfs_pack_free. */
pfs_pack        *pfs_pack_load_memory(const void *data, size_t size);
void             pfs_pack_free(pfs_pack *p);
pfs_image       *pfs_pack_image(pfs_pack *p, const char *name);
const pfs_frame *pfs_pack_frames(pfs_pack *p, const char *name, int *count);
pfs_music       *pfs_pack_music(pfs_pack *p, const char *name);
pfs_sound       *pfs_pack_sound(pfs_pack *p, const char *name);
/* Sounds by number, in the order the manifest lists them (0 first), for
 * games that prefer numbered sound banks to names. NULL if out of range. */
int              pfs_pack_sound_count(pfs_pack *p);
pfs_sound       *pfs_pack_sound_at(pfs_pack *p, int index);
/* Raw bytes of a "data" entry. */
const void      *pfs_pack_data(pfs_pack *p, const char *name, size_t *size);

#ifdef __cplusplus
}
#endif
#endif
