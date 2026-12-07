# pfs_gl Command Reference

Every command in the pfs_gl engine's public API (`include/pfs/pfs.h`),
grouped by what it does. Each entry gives a brief description, the
syntax, its parameters, what it returns, and a short example.

For how the pieces fit together (the frame loop, the render pipeline,
3D cameras, lighting and so on), see `docs/ENGINE.md`. For asset packs and
the manifest format, see `docs/ASSETS.md`.

## Contents

1. [Conventions](#1-conventions)
2. [Lifecycle and window](#2-lifecycle-and-window)
3. [Input](#3-input)
4. [Images](#4-images)
5. [Painting](#5-painting)
6. [Canvas](#6-canvas)
7. [Layers](#7-layers)
8. [Sprites](#8-sprites)
9. [UI images](#9-ui-images)
10. [Image fonts](#10-image-fonts)
11. [Camera](#11-camera)
12. [Observer](#12-observer)
13. [Lighting](#13-lighting)
14. [Brightness and screen effects](#14-brightness-and-screen-effects)
15. [Debug text and screenshots](#15-debug-text-and-screenshots)
16. [Master volume](#16-master-volume)
17. [Music](#17-music)
18. [Sound effects](#18-sound-effects)
19. [Asset packs](#19-asset-packs)
20. [The asset packer tool](#20-the-asset-packer-tool)
21. [Command index](#21-command-index)

---

## 1. Conventions

* **Including it:** `#include "pfs/pfs.h"` and link with the `pfs` library.
* **World coordinates** are pixels with the origin at the top-left and
  +y down. A layer with `z = n` lies on the plane at depth
  `n × PFS_LAYER_DEPTH` (16); higher z is nearer the camera.
* **UI coordinates** are virtual-screen pixels (320×240 by default),
  origin at the top-left.
* **Colours** are `0xRRGGBB` integers, with alpha as a separate 0–1
  float. The painting commands are the exception: they take a 32-bit
  `0xRRGGBBAA`.
* **Angles** are in radians.
* **Ownership:** everything the engine creates is owned by the engine.
  It's freed when `pfs_run` returns, or earlier by the matching `_free`
  command. Anything handed out by an asset pack belongs to the pack.
* **Events are flags, not callbacks.** Check them each frame in `update`
  (for example `pfs_key_pressed`, `pfs_sound_triggered`).
* **When to call:** most commands are meant for the `init` and `update`
  callbacks, inside `pfs_run`.

---

## 2. Lifecycle and window

### Structures

**`pfs_config`**: settings for `pfs_run`. Get one with `pfs_default_config`
and change what you need.

| Field | Default | Meaning |
|---|---|---|
| `const char *title` | `"pfs_gl"` | Window title. |
| `int virtual_width` | `320` | Width the scene is drawn at, in pixels. |
| `int virtual_height` | `240` | Height the scene is drawn at, in pixels. |
| `int window_scale` | `3` | Starting window size = virtual size × this. |
| `int target_fps` | `60` | Logic and frame rate. `update` gets `dt = 1 / target_fps`. |
| `int vsync` | `1` | 1 = ask for vsync. |
| `uint32_t clear_color` | `0x000000` | Colour behind everything (`0xRRGGBB`). |
| `int fullscreen` | `0` | 1 = start full screen. |

**`pfs_callbacks`**: your game's three entry points. Any of them may be `NULL`.

| Field | Called |
|---|---|
| `int (*init)(void *user)` | Once, after the window and OpenGL exist. Load assets and build the scene here. Return 0 for success; anything else stops the engine. |
| `void (*update)(void *user, float dt)` | Once per frame, with a fixed `dt` (seconds). Read input, move things, set flags. |
| `void (*shutdown)(void *user)` | Once, before the engine tears down. Assets are still valid. |

### pfs_default_config

Returns a config filled with the defaults above (320×240, scale 3,
60 fps, vsync, windowed).

**Syntax**
```c
pfs_config pfs_default_config(void);
```

**Parameters:** none.

**Returns:** a `pfs_config`.

**Example**
```c
pfs_config cfg = pfs_default_config();
cfg.title = "My Game";
cfg.window_scale = 4;
```

### pfs_run

Starts the engine: it opens the window, calls `init`, then runs the frame
loop until `pfs_quit` is called or the window is closed. Then it calls
`shutdown` and cleans everything up.

**Syntax**
```c
int pfs_run(const pfs_config *cfg, const pfs_callbacks *cb, void *user);
```

**Parameters**

| Parameter | Description |
|---|---|
| `cfg` | Settings. `NULL` uses the defaults. |
| `cb` | Your callbacks. |
| `user` | Any pointer you like (usually your game state). It's passed to every callback. |

**Returns:** 0 on a clean exit, 1 if the window or OpenGL could not be
set up, or 2 if `init` failed.

**Example**
```c
int main(void)
{
    static game g;
    pfs_config cfg = pfs_default_config();
    pfs_callbacks cb = { game_init, game_update, NULL };
    return pfs_run(&cfg, &cb, &g);
}
```

### pfs_quit

Asks the engine to stop at the end of the current frame. `pfs_run` then
returns.

**Syntax**
```c
void pfs_quit(void);
```

**Parameters:** none.

**Example**
```c
if (pfs_key_pressed(PFS_KEY_ESCAPE)) pfs_quit();
```

### pfs_time

Seconds since `pfs_run` started.

**Syntax**
```c
double pfs_time(void);
```

**Returns:** elapsed time in seconds.

**Example**
```c
float bob = sinf((float)pfs_time() * 3.0f) * 2.0f;
```

### pfs_frame_count

Number of frames rendered so far.

**Syntax**
```c
uint64_t pfs_frame_count(void);
```

**Returns:** the frame count (0 during the first `update`).

**Example**
```c
if (pfs_frame_count() % 60 == 0) spawn_enemy();   /* once a second at 60 fps */
```

### pfs_fps

The measured frame rate. It updates twice a second.

**Syntax**
```c
float pfs_fps(void);
```

**Returns:** frames per second.

**Example**
```c
pfs_debug_text(8, 8, 0xffffff, 0, "FPS %.0f", pfs_fps());
```

### pfs_window_size

The window's drawable size in real screen pixels. This is not the
virtual size.

**Syntax**
```c
void pfs_window_size(int *w, int *h);
```

**Parameters**

| Parameter | Description |
|---|---|
| `w` | Receives the width. |
| `h` | Receives the height. |

**Example**
```c
int ww, wh;
pfs_window_size(&ww, &wh);
pfs_debug_text(8, wh - 24, 0xffffff, 0, "bottom left");
```

### pfs_set_fullscreen

Switches full screen on or off. Full screen covers the monitor at the
desktop's own resolution. The game is still drawn at the virtual size and
scaled up by the largest whole number that fits, with black bars around
it. The mouse cursor is hidden while full screen.

**Syntax**
```c
int pfs_set_fullscreen(int on);
```

**Parameters**

| Parameter | Description |
|---|---|
| `on` | 1 = full screen, 0 = windowed (the previous window size is restored). |

**Returns:** 0, or -1 if it failed.

**Example**
```c
pfs_set_fullscreen(1);
```

### pfs_fullscreen

Tells you whether the game is full screen now.

**Syntax**
```c
int pfs_fullscreen(void);
```

**Returns:** 1 if full screen, 0 if windowed.

**Example**
```c
pfs_debug_text(8, 8, 0xffffff, 0, pfs_fullscreen() ? "full screen" : "window");
```

### pfs_toggle_fullscreen

Switches between full screen and windowed. The engine binds no key for
this, so call it from your own key handling.

**Syntax**
```c
int pfs_toggle_fullscreen(void);
```

**Returns:** the new state (1 = full screen).

**Example**
```c
if (pfs_key_pressed(PFS_KEY_F11)) pfs_toggle_fullscreen();
```

### pfs_base_path

The folder containing the game's executable, ending with a separator.
Use it to find packs shipped next to the game.

**Syntax**
```c
const char *pfs_base_path(void);
```

**Returns:** the path, or `""` if it's unknown.

**Example**
```c
char path[1024];
snprintf(path, sizeof path, "%sgame.pfs", pfs_base_path());
pfs_pack *pack = pfs_pack_load(path);
```

---

## 3. Input

The engine reads the keyboard and the first gamepad. Gamepads can be
plugged in or out at any time, and SDL recognises most of them (Xbox,
PlayStation, Switch Pro and many others). There are three ways to read
input:

* **Pad buttons** (`pfs_button`): a virtual console pad. The keyboard and
  the gamepad both feed it.
* **Pad axes** (`pfs_axis`): the analog sticks and triggers, from the
  gamepad only.
* **Raw keys**: keyboard scancodes, which are layout independent (the key
  in the "A" position is `PFS_KEY_A` on any layout).

**Pad buttons.** The face buttons are named by **position**, Xbox style:
A at the bottom, B on the right, X on the left, Y at the top. That's
whatever the pad prints on them; on a PlayStation pad, A is Cross and Y
is Triangle.

| Button | Keyboard | Gamepad |
|---|---|---|
| `PFS_BTN_UP` / `DOWN` / `LEFT` / `RIGHT` | arrow keys or W/S/A/D | d-pad, or left stick pushed past about 37% |
| `PFS_BTN_A` | Z or J | A (bottom) |
| `PFS_BTN_B` | X or K | B (right) |
| `PFS_BTN_X` | L | X (left) |
| `PFS_BTN_Y` | I | Y (top) |
| `PFS_BTN_L` / `PFS_BTN_R` | none | left / right shoulder (LB / RB, L1 / R1) |
| `PFS_BTN_L2` / `PFS_BTN_R2` | none | left / right trigger (LT / RT, L2 / R2), pressed past half way |
| `PFS_BTN_L3` / `PFS_BTN_R3` | none | left / right stick click |
| `PFS_BTN_START` | Enter | Start |
| `PFS_BTN_SELECT` | Tab | Back / Select |

**Pad axes**

| Axis | Range | Meaning |
|---|---|---|
| `PFS_AXIS_LEFT_X` / `PFS_AXIS_LEFT_Y` | −1 … 1 | Left stick. +x is right, +y is **down** (the screen direction). |
| `PFS_AXIS_RIGHT_X` / `PFS_AXIS_RIGHT_Y` | −1 … 1 | Right stick, same directions. |
| `PFS_AXIS_L2` / `PFS_AXIS_R2` | 0 … 1 | Left / right trigger: 0 released, 1 fully pressed. |

**Stick dead zone:**
* The sticks have a round **dead zone** (default 0.2 of full tilt) so a
  stick at rest reads exactly 0.
* Past the dead zone, values rise smoothly from 0, so there's no jump.
* A stick's length never goes over 1, even on the diagonals.

With no gamepad, every axis reads 0.

**Named keys:** `PFS_KEY_A`–`PFS_KEY_Z`, `PFS_KEY_0`–`PFS_KEY_9`,
`PFS_KEY_F1`–`PFS_KEY_F12`, `PFS_KEY_RETURN`, `PFS_KEY_ESCAPE`,
`PFS_KEY_BACKSPACE`, `PFS_KEY_TAB`, `PFS_KEY_SPACE`, `PFS_KEY_MINUS`,
`PFS_KEY_EQUALS`, `PFS_KEY_LEFTBRACKET`, `PFS_KEY_RIGHTBRACKET`,
`PFS_KEY_UP` / `DOWN` / `LEFT` / `RIGHT`, `PFS_KEY_LCTRL` / `RCTRL`,
`PFS_KEY_LSHIFT` / `RSHIFT`, `PFS_KEY_LALT` / `RALT`. Any other key can be
read by its USB-HID scancode number (the same numbers SDL uses).

### pfs_button_down

Whether a pad button is held this frame.

**Syntax**
```c
int pfs_button_down(pfs_button b);
```

**Parameters**

| Parameter | Description |
|---|---|
| `b` | The button, e.g. `PFS_BTN_LEFT`. |

**Returns:** 1 while held, otherwise 0.

**Example**
```c
if (pfs_button_down(PFS_BTN_LEFT)) hero->x -= 60 * dt;
```

### pfs_button_pressed

Whether a pad button went down this frame. It's true for one frame per
press.

**Syntax**
```c
int pfs_button_pressed(pfs_button b);
```

**Parameters**

| Parameter | Description |
|---|---|
| `b` | The button. |

**Returns:** 1 on the frame it was pressed, otherwise 0.

**Example**
```c
if (pfs_button_pressed(PFS_BTN_A)) jump();
if (pfs_button_pressed(PFS_BTN_R2)) fire();    /* trigger pulled past half way */
```

### pfs_pad_axis

Reads an analog stick or trigger.

**Syntax**
```c
float pfs_pad_axis(pfs_axis a);
```

**Parameters**

| Parameter | Description |
|---|---|
| `a` | The axis, e.g. `PFS_AXIS_LEFT_X`. |

**Returns:**
* sticks: −1 to 1, after the dead zone;
* triggers: 0 to 1;
* 0 with no gamepad.

**Example**
```c
/* walk at a speed that follows how far the stick is pushed */
hero->x += pfs_pad_axis(PFS_AXIS_LEFT_X) * 80 * dt;
hero->y += pfs_pad_axis(PFS_AXIS_LEFT_Y) * 80 * dt;
```

### pfs_pad_set_deadzone

Sets the sticks' dead zone: how far a stick must be pushed before it
reads anything. Raise it for worn sticks that drift; lower it for very
fine aiming.

**Syntax**
```c
void pfs_pad_set_deadzone(float dz);
```

**Parameters**

| Parameter | Description |
|---|---|
| `dz` | A fraction of full tilt, 0–0.9 (clamped). The default is 0.2. |

**Example**
```c
pfs_pad_set_deadzone(0.3f);
```

### pfs_pad_deadzone

The sticks' current dead zone.

**Syntax**
```c
float pfs_pad_deadzone(void);
```

**Returns:** the dead zone, 0–0.9.

**Example**
```c
pfs_font_writef(menu, 0, 100, 96, "DEAD ZONE %d%%", (int)(pfs_pad_deadzone() * 100 + 0.5f));
```

### pfs_pad_connected

Whether a gamepad is in use.

**Syntax**
```c
int pfs_pad_connected(void);
```

**Returns:** 1 if a gamepad is connected, otherwise 0.

**Example**
```c
pfs_font_write(hud, 0, 80, 200, pfs_pad_connected() ? "PRESS A" : "PRESS Z");
```

### pfs_pad_name

The connected gamepad's name, as SDL reports it.

**Syntax**
```c
const char *pfs_pad_name(void);
```

**Returns:** the name, or `""` if there's no gamepad.

**Example**
```c
pfs_debug_text(8, 8, 0xffffff, 0, "pad: %s", pfs_pad_connected() ? pfs_pad_name() : "none");
```

### pfs_key_down

Whether a key is held this frame.

**Syntax**
```c
int pfs_key_down(int scancode);
```

**Parameters**

| Parameter | Description |
|---|---|
| `scancode` | A `PFS_KEY_…` value or a raw scancode. |

**Returns:** 1 while held, otherwise 0.

**Example**
```c
int running = pfs_key_down(PFS_KEY_LSHIFT) || pfs_key_down(PFS_KEY_RSHIFT);
```

### pfs_key_pressed

Whether a key went down this frame. It's true for one frame per press.

**Syntax**
```c
int pfs_key_pressed(int scancode);
```

**Parameters**

| Parameter | Description |
|---|---|
| `scancode` | A `PFS_KEY_…` value or a raw scancode. |

**Returns:** 1 on the frame it was pressed, otherwise 0.

**Example**
```c
if (pfs_key_pressed(PFS_KEY_RETURN) && pfs_key_down(PFS_KEY_LALT))
    pfs_toggle_fullscreen();
```

---

## 4. Images

A `pfs_image` is a picture on the graphics card. Most come from an asset
pack (`pfs_pack_image`), but you can also load or create them directly.

**Image flags** (combine them with `|`):

| Flag | Meaning |
|---|---|
| `PFS_IMAGE_REPEAT` | The image wraps. Needed for tiling background/effect layers; painting on it also wraps. |
| `PFS_IMAGE_SMOOTH` | Bilinear filtering. The default (0) is crisp pixels. |

### pfs_image_create

Creates an image from raw pixels.

**Syntax**
```c
pfs_image *pfs_image_create(int w, int h, const uint8_t *rgba, int flags);
```

**Parameters**

| Parameter | Description |
|---|---|
| `w`, `h` | Size in pixels. |
| `rgba` | `w × h × 4` bytes (R, G, B, A per pixel), top row first. Pass zeroed memory for a fully transparent image. |
| `flags` | Image flags, or 0. |

**Returns:** the image, or `NULL` on failure.

**Example**
```c
uint8_t *clear = calloc(640 * 400, 4);
pfs_image *decal_img = pfs_image_create(640, 400, clear, 0);
free(clear);
```

### pfs_image_load

Loads a PNG, BMP or TGA file.

**Syntax**
```c
pfs_image *pfs_image_load(const char *path, int flags);
```

**Parameters**

| Parameter | Description |
|---|---|
| `path` | The file to load (relative to the current folder; see `pfs_base_path`). |
| `flags` | Image flags, or 0. |

**Returns:** the image, or `NULL` if it can't be read or decoded.

**Example**
```c
pfs_image *title = pfs_image_load("title.png", 0);
```

### pfs_image_load_memory

Decodes a PNG, BMP or TGA file that's already in memory.

**Syntax**
```c
pfs_image *pfs_image_load_memory(const void *data, size_t size, int flags);
```

**Parameters**

| Parameter | Description |
|---|---|
| `data` | The file's bytes. They can be freed afterwards. |
| `size` | Number of bytes. |
| `flags` | Image flags, or 0. |

**Returns:** the image, or `NULL` on failure.

**Example**
```c
size_t n;
const void *png = pfs_pack_data(pack, "logo_png", &n);
pfs_image *logo = pfs_image_load_memory(png, n, 0);
```

### pfs_image_free

Frees an image. It also clears it from the observer and from any fonts
that use it. Free sprites, layers and UI images that use it first. Don't
free images that belong to a pack; the pack frees them.

**Syntax**
```c
void pfs_image_free(pfs_image *img);
```

**Parameters**

| Parameter | Description |
|---|---|
| `img` | The image (`NULL` is ignored). |

**Example**
```c
pfs_image_free(title);
```

### pfs_image_width

The width of an image in pixels.

**Syntax**
```c
int pfs_image_width(const pfs_image *img);
```

**Parameters**

| Parameter | Description |
|---|---|
| `img` | The image. |

**Returns:** width in pixels (0 for `NULL`).

**Example**
```c
float centre_x = (320 - pfs_image_width(logo)) / 2.0f;
```

### pfs_image_height

The height of an image in pixels.

**Syntax**
```c
int pfs_image_height(const pfs_image *img);
```

**Parameters**

| Parameter | Description |
|---|---|
| `img` | The image. |

**Returns:** height in pixels (0 for `NULL`).

**Example**
```c
float centre_y = (240 - pfs_image_height(logo)) / 2.0f;
```

### pfs_image_pixel

Reads one pixel of an image, including any paint added to it. The first
read (or paint) of an image copies it back from the graphics card once.

**Syntax**
```c
uint32_t pfs_image_pixel(pfs_image *img, int x, int y);
```

**Parameters**

| Parameter | Description |
|---|---|
| `img` | The image. |
| `x`, `y` | Pixel position. On a `PFS_IMAGE_REPEAT` image it wraps. |

**Returns:** the colour as `0xRRGGBBAA`, or 0 outside a non-repeating
image.

**Example**
```c
int painted = (pfs_image_pixel(decal_img, 100, 50) & 0xFF) != 0;   /* any alpha there? */
```

---

## 5. Painting

These commands paint into an image permanently: the paint stays until the
image (or its pack) is freed, and it shows everywhere that image is used.
The colour is a 32-bit **`0xRRGGBBAA`**:

* `AA = 0xFF` covers whatever is there.
* A lower alpha blends over it.
* `AA = 0` does nothing.

On images made with `PFS_IMAGE_REPEAT`, painting wraps across the edges.

**Tiled layers repeat the paint:** a repeating layer shows one small image
many times, so a mark painted on it appears on every copy. For marks that
belong to one place in the world, paint a transparent, world-sized image
on its own layer (see the example under `pfs_layer_paint_circle`).

### pfs_image_paint_circle

Paints a filled circle into an image. It's hard-edged: a pixel is painted
when its centre is inside the radius.

**Syntax**
```c
void pfs_image_paint_circle(pfs_image *img, float x, float y, float radius, uint32_t rgba);
```

**Parameters**

| Parameter | Description |
|---|---|
| `img` | The image to paint. |
| `x`, `y` | Centre in image pixels (0, 0 = the image's top-left corner). |
| `radius` | Radius in pixels. |
| `rgba` | Colour `0xRRGGBBAA`. |

**Example**
```c
pfs_image_paint_circle(map, 40, 25, 6, 0xff000080);   /* half-opaque red blob */
```

### pfs_image_paint_sprite

Stamps a sprite into an image, exactly as the sprite would be drawn. It
uses the sprite's current frame, flip, scale, tint and alpha, with the
frame's hotspot at `x, y`. Not included: the sprite layer's tint/alpha and
the lighting. The sprite's `visible` flag is ignored, so a hidden sprite
can be used as a stamp.

**Syntax**
```c
void pfs_image_paint_sprite(pfs_image *img, const pfs_sprite *s, float x, float y);
```

**Parameters**

| Parameter | Description |
|---|---|
| `img` | The image to paint. |
| `s` | The sprite to stamp. |
| `x`, `y` | Where the hotspot goes, in image pixels. |

**Example**
```c
pfs_image_paint_sprite(map, footprint, 64, 80);
```

### pfs_layer_paint_circle

Paints a circle into a background or effect layer's image at a **world**
position. That's where that point is drawn right now: the layer's offset,
parallax and the current camera are all taken into account.

**Syntax**
```c
void pfs_layer_paint_circle(pfs_layer *layer, float x, float y, float radius, uint32_t rgba);
```

**Parameters**

| Parameter | Description |
|---|---|
| `layer` | A background or effect layer with an image. |
| `x`, `y` | World position, in the same coordinates as sprites. |
| `radius` | Radius in pixels. |
| `rgba` | Colour `0xRRGGBBAA`. |

**Example**
```c
/* a decal layer just above the ground (same z, created after it) */
uint8_t *clear = calloc((size_t)WORLD_W * WORLD_H, 4);
pfs_layer *decals = pfs_layer_background(0, pfs_image_create(WORLD_W, WORLD_H, clear, 0), 0);
free(clear);
/* later: a scorch mark under the hero */
pfs_layer_paint_circle(decals, hero->x, hero->y, 10, 0x1a1c2c60);
```

### pfs_layer_paint_sprite

Stamps a sprite into a background or effect layer's image, at the place
where the sprite's own `x, y` falls on that layer. The sprite can be on
any layer. The rules are the same as for `pfs_image_paint_sprite`.

**Syntax**
```c
void pfs_layer_paint_sprite(pfs_layer *layer, const pfs_sprite *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `layer` | A background or effect layer with an image. |
| `s` | The sprite to stamp. |

**Example**
```c
float a = hero->alpha;
hero->alpha = 0.45f;                  /* stamp a faded copy */
pfs_layer_paint_sprite(decals, hero);
hero->alpha = a;
```

### pfs_layer_image_point

Converts a world position on a background or effect layer into pixel
coordinates in that layer's image. The painting commands use this to
place their paint.

**Syntax**
```c
int pfs_layer_image_point(const pfs_layer *layer, float x, float y, float *ix, float *iy);
```

**Parameters**

| Parameter | Description |
|---|---|
| `layer` | A background or effect layer. |
| `x`, `y` | World position. |
| `ix`, `iy` | Receive the image pixel position. It isn't wrapped, so on a repeating image it may be outside 0…size. |

**Returns:** 1, or 0 if the layer has no image or is a sprite/UI layer.

**Example**
```c
float ix, iy;
if (pfs_layer_image_point(decals, hero->x, hero->y, &ix, &iy))
    printf("hero stands on decal pixel %.0f, %.0f\n", ix, iy);
```

---

## 6. Canvas

A `pfs_canvas` is an image held in ordinary memory, for building pictures
in code (procedural art, or pixel art written as strings) before turning
it into a `pfs_image`. Its fields are `int w, h` and `uint8_t *px`
(`w × h × 4` bytes, RGBA, top row first).

**`pfs_palette_entry`** maps a character to a colour for
`pfs_canvas_art`: `char ch`, `uint32_t rgb` (`0xRRGGBB`), `uint8_t alpha`
(0–255; 0 counts as 255).

### pfs_canvas_new

Creates a canvas, fully transparent.

**Syntax**
```c
pfs_canvas *pfs_canvas_new(int w, int h);
```

**Parameters**

| Parameter | Description |
|---|---|
| `w`, `h` | Size in pixels. |

**Returns:** the canvas, or `NULL`.

**Example**
```c
pfs_canvas *c = pfs_canvas_new(64, 64);
```

### pfs_canvas_free

Frees a canvas. Images already made from it are not affected.

**Syntax**
```c
void pfs_canvas_free(pfs_canvas *c);
```

**Parameters**

| Parameter | Description |
|---|---|
| `c` | The canvas (`NULL` is ignored). |

**Example**
```c
pfs_canvas_free(c);
```

### pfs_canvas_set

Sets one pixel. Positions off the canvas are ignored.

**Syntax**
```c
void pfs_canvas_set(pfs_canvas *c, int x, int y, uint32_t rgb, uint8_t a);
```

**Parameters**

| Parameter | Description |
|---|---|
| `c` | The canvas. |
| `x`, `y` | Pixel position. |
| `rgb` | Colour `0xRRGGBB`. |
| `a` | Alpha, 0–255. It replaces the pixel; it doesn't blend. |

**Example**
```c
pfs_canvas_set(c, 10, 10, 0xff0000, 255);
```

### pfs_canvas_fill

Fills a rectangle.

**Syntax**
```c
void pfs_canvas_fill(pfs_canvas *c, int x, int y, int w, int h, uint32_t rgb, uint8_t a);
```

**Parameters**

| Parameter | Description |
|---|---|
| `c` | The canvas. |
| `x`, `y` | Top-left corner. |
| `w`, `h` | Size. |
| `rgb` | Colour `0xRRGGBB`. |
| `a` | Alpha, 0–255. |

**Example**
```c
pfs_canvas_fill(c, 0, 0, 64, 8, 0x1a1c2c, 200);   /* dark bar along the top */
```

### pfs_canvas_art

Draws pixel art written as strings, one string per row. Each character is
looked up in the palette. `'.'`, `' '` and characters not in the palette
are transparent (left unchanged).

**Syntax**
```c
void pfs_canvas_art(pfs_canvas *c, int x, int y, const char *const *rows, int count,
                    const pfs_palette_entry *pal, int pal_count);
```

**Parameters**

| Parameter | Description |
|---|---|
| `c` | The canvas. |
| `x`, `y` | Where the art's top-left goes. |
| `rows` | Array of strings, one per row. |
| `count` | Number of rows. |
| `pal` | The palette. |
| `pal_count` | Number of palette entries. |

**Example**
```c
static const pfs_palette_entry pal[] = { {'k', 0x1a1c2c, 0}, {'c', 0x73eff7, 0} };
static const char *gem[] = { "..kk..", ".kcck.", "kcccck", ".kcck.", "..kk.." };
pfs_canvas_art(c, 0, 0, gem, 5, pal, 2);
```

### pfs_canvas_to_image

Makes an image from a canvas. Later changes to the canvas don't affect the
image.

**Syntax**
```c
pfs_image *pfs_canvas_to_image(const pfs_canvas *c, int flags);
```

**Parameters**

| Parameter | Description |
|---|---|
| `c` | The canvas. |
| `flags` | Image flags, or 0. |

**Returns:** the image, or `NULL`.

**Example**
```c
pfs_image *sheet = pfs_canvas_to_image(c, 0);
pfs_canvas_free(c);
```

---

## 7. Layers

The scene is a stack of layers. They're drawn in groups, in this order:

1. **world:** background and sprite layers, ordered by z;
2. **effect** layers, ordered by z;
3. **UI** layers, ordered by z.

Layers with equal z are drawn in the order they were created.

| Kind | Created with | Holds | Lit |
|---|---|---|---|
| Background | `pfs_layer_background` | one image (can tile) | yes |
| Sprites | `pfs_layer_sprites` | sprites in world space | yes |
| Effect | `pfs_layer_effect` | one image, drawn after the world | no |
| UI | `pfs_layer_ui` | sprites and text in screen pixels | no |

**Layer fields** (`pfs_layer`), all of which you can change at any time:

| Field | Default | Meaning |
|---|---|---|
| `int z` | as created | Draw order within its group; also its depth plane (`z × 16`). Higher = nearer. |
| `int visible` | 1 | 0 hides the layer and everything on it. |
| `float alpha` | 1 | Whole-layer opacity, 0–1. |
| `uint32_t tint` | `0xFFFFFF` | Colour multiplied in (`0xRRGGBB`). |
| `int flags` | as created | `PFS_REPEAT_X`, `PFS_REPEAT_Y`, `PFS_SORT_Y`. |
| `pfs_image *image` | as created | Background/effect: the image. Swap it any time (use a `PFS_IMAGE_REPEAT` image if the layer repeats). |
| `float offset_x, offset_y` | 0 | Background/effect: where the image's top-left sits. Animate it to make the layer drift. |
| `float scroll_x, scroll_y` | 1 | Background/effect: scroll speed relative to the camera. 1 = moves with the world, 0.5 = distant parallax, 0 = fixed to the screen. |
| `kind`, `sprites`, `sprite_count` | | Read only. |

**Layer flags:**

| Flag | Meaning |
|---|---|
| `PFS_REPEAT_X` / `PFS_REPEAT_Y` | Tile the image endlessly in that direction. |
| `PFS_SORT_Y` | Sprite layers: draw sprites lower on the screen last, so they overlap the ones above. |

### pfs_layer_background

Creates a background layer: one image in the world, lit by the scene's
lighting.

**Syntax**
```c
pfs_layer *pfs_layer_background(int z, pfs_image *img, int flags);
```

**Parameters**

| Parameter | Description |
|---|---|
| `z` | Draw order and depth. |
| `img` | The image. |
| `flags` | `PFS_REPEAT_X`, `PFS_REPEAT_Y`, or 0. |

**Returns:** the layer.

**Example**
```c
pfs_layer *ground = pfs_layer_background(0, pfs_pack_image(pack, "ground"),
                                         PFS_REPEAT_X | PFS_REPEAT_Y);
```

### pfs_layer_effect

Creates an effect layer: like a background layer, but drawn after the
whole world and not lit. Use it for cloud shadows, fog, rain and similar.

**Syntax**
```c
pfs_layer *pfs_layer_effect(int z, pfs_image *img, int flags);
```

**Parameters**

| Parameter | Description |
|---|---|
| `z` | Order among effect layers, and depth. |
| `img` | The image. |
| `flags` | `PFS_REPEAT_X`, `PFS_REPEAT_Y`, or 0. |

**Returns:** the layer.

**Example**
```c
pfs_layer *clouds = pfs_layer_effect(0, pfs_pack_image(pack, "clouds"),
                                     PFS_REPEAT_X | PFS_REPEAT_Y);
clouds->scroll_x = clouds->scroll_y = 1.15f;
```

### pfs_layer_sprites

Creates a sprite layer for world sprites, which are lit.

**Syntax**
```c
pfs_layer *pfs_layer_sprites(int z, int flags);
```

**Parameters**

| Parameter | Description |
|---|---|
| `z` | Draw order and depth. |
| `flags` | `PFS_SORT_Y`, or 0. |

**Returns:** the layer.

**Example**
```c
pfs_layer *objects = pfs_layer_sprites(1, PFS_SORT_Y);
```

### pfs_layer_ui

Creates a UI layer for sprites, UI images and font text. It's drawn on top
of the scene in screen pixels, isn't lit, and isn't moved by the camera.

**Syntax**
```c
pfs_layer *pfs_layer_ui(int z);
```

**Parameters**

| Parameter | Description |
|---|---|
| `z` | Order among UI layers. |

**Returns:** the layer.

**Example**
```c
pfs_layer *hud = pfs_layer_ui(0);
```

### pfs_layer_free

Removes a layer and frees every sprite on it. Its image is not freed.

**Syntax**
```c
void pfs_layer_free(pfs_layer *layer);
```

**Parameters**

| Parameter | Description |
|---|---|
| `layer` | The layer (`NULL` is ignored). |

**Example**
```c
pfs_layer_free(pause_menu);
```

The painting commands for layers (`pfs_layer_paint_circle`,
`pfs_layer_paint_sprite`, `pfs_layer_image_point`) are in
[section 5](#5-painting).

---

## 8. Sprites

A sprite shows one frame at a time from a table of frames, at a position.
It lives on a sprite layer (world pixels) or a UI layer (screen pixels).

**`pfs_frame`** is a rectangle on an image plus its hotspot. The hotspot is
placed at the sprite's `x, y`.

| Field | Meaning |
|---|---|
| `pfs_image *image` | The image. |
| `int x, y, w, h` | The rectangle on the image. |
| `int hot_x, hot_y` | The hotspot, relative to the rectangle. |

**Sprite fields** (`pfs_sprite`), which you can change at any time:

| Field | Default | Meaning |
|---|---|---|
| `float x, y` | 0 | Hotspot position. |
| `int width, height` | frame 0's size | Collision box size. |
| `int hot_x, hot_y` | frame 0's hotspot | Hotspot within the collision box. |
| `const pfs_frame *frames` | as created | Frame table. It isn't copied, so it must stay valid. |
| `int frame_count` | as created | Number of frames. |
| `int frame` | 0 | Current frame. |
| `int visible` | 1 | 0 hides the sprite. |
| `int flip_x, flip_y` | 0 | Mirror horizontally / vertically (around the hotspot). |
| `float alpha` | 1 | Opacity, 0–1. |
| `uint32_t tint` | `0xFFFFFF` | Colour multiplied in. |
| `float scale` | 1 | Size multiplier. |
| `anim_first`, `anim_count`, `anim_fps`, `anim_time` | 0 | Animation state (set with `pfs_sprite_play`). |
| `void *user` | `NULL` | Free for your own use. |
| `pfs_layer *layer` | | The layer it's on (read only). |

**`pfs_rect`** is `float x, y, w, h`.

### pfs_sprite_new

Creates a sprite on a sprite or UI layer. Its collision box and hotspot
start as frame 0's.

**Syntax**
```c
pfs_sprite *pfs_sprite_new(pfs_layer *layer, const pfs_frame *frames, int count);
```

**Parameters**

| Parameter | Description |
|---|---|
| `layer` | A sprite or UI layer. |
| `frames` | The frame table (for example from `pfs_pack_frames`). It must outlive the sprite. |
| `count` | Number of frames. |

**Returns:** the sprite, or `NULL` (for example if the layer is the wrong kind).

**Example**
```c
int n;
const pfs_frame *walk = pfs_pack_frames(pack, "hero_down", &n);
pfs_sprite *hero = pfs_sprite_new(objects, walk, n);
hero->x = 160; hero->y = 120;
```

### pfs_sprite_free

Removes a sprite from its layer and frees it.

**Syntax**
```c
void pfs_sprite_free(pfs_sprite *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sprite (`NULL` is ignored). |

**Example**
```c
pfs_sprite_free(enemy);
```

### pfs_sprite_play

Plays an animation: it cycles frames `first … first + count − 1` at `fps`
frames per second, looping. If you call it again with the same values,
it keeps playing rather than restarting, so it's safe to call every frame.

**Syntax**
```c
void pfs_sprite_play(pfs_sprite *s, int first, int count, float fps);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sprite. |
| `first` | First frame of the cycle. |
| `count` | Number of frames in the cycle. |
| `fps` | Speed. 0 or less stops the animation; then set `frame` yourself. |

**Example**
```c
if (moving) pfs_sprite_play(hero, 0, 4, 8);
else        pfs_sprite_play(hero, 0, 1, 0);   /* stand still on frame 0 */
```

### pfs_sprite_box

The sprite's collision box in its layer's coordinates. It's placed from
`x, y`, `hot_x, hot_y`, `width, height` and `scale`.

**Syntax**
```c
pfs_rect pfs_sprite_box(const pfs_sprite *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sprite. |

**Returns:** the box.

**Example**
```c
pfs_rect r = pfs_sprite_box(hero);
if (r.x < 0) hero->x -= r.x;            /* keep the hero on the map */
```

### pfs_sprite_overlap

Tests whether two sprites' collision boxes overlap.

**Syntax**
```c
int pfs_sprite_overlap(const pfs_sprite *a, const pfs_sprite *b);
```

**Parameters**

| Parameter | Description |
|---|---|
| `a`, `b` | The two sprites. |

**Returns:** 1 if they overlap, otherwise 0.

**Example**
```c
if (gem->visible && pfs_sprite_overlap(hero, gem)) {
    gem->visible = 0;
    pfs_sound_play(chime, 0);
}
```

---

## 9. UI images

### pfs_ui_image

Puts a whole image on a layer, placed by its top-left corner. There's no
hotspot and no frames to manage. The result is an ordinary sprite, so
`x`, `y`, `visible`, `alpha`, `tint` and `scale` work as usual. Remove it
with `pfs_sprite_free`, and free it before its image.

**Syntax**
```c
pfs_sprite *pfs_ui_image(pfs_layer *layer, pfs_image *img, float x, float y);
```

**Parameters**

| Parameter | Description |
|---|---|
| `layer` | A UI layer (a world sprite layer also works). |
| `img` | The image. |
| `x`, `y` | Top-left position (screen pixels on a UI layer). |

**Returns:** the sprite, or `NULL`.

**Example**
```c
pfs_sprite *panel = pfs_ui_image(hud, pfs_pack_image(pack, "panel"), 232, 4);
```

### pfs_ui_image_set

Changes the image a UI image shows. Its size follows the new image.

**Syntax**
```c
void pfs_ui_image_set(pfs_sprite *s, pfs_image *img);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | A sprite from `pfs_ui_image`. |
| `img` | The new image. |

**Example**
```c
pfs_ui_image_set(panel, pfs_pack_image(pack, low_health ? "panel_red" : "panel"));
```

---

## 10. Image fonts

A font is a table of characters cut from images. There are 16 font slots,
numbered `0` to `PFS_MAX_FONTS − 1`.

* **Case:** characters are case sensitive.
* **Width:** each character's width is also how far the next character
  moves along, so include any gap between letters in it.
* **Missing characters** are not drawn and take no space. Define `' '`
  (point it at any empty area) to get spaces.

**`pfs_glyph`**: one character of a font.

| Field | Meaning |
|---|---|
| `char ch` | The character. |
| `pfs_image *image` | The image it's on. |
| `int x, y` | Top-left of the character on the image. |
| `int w` | Its width in pixels. |

### pfs_font_define

Defines (or replaces) a font: its height and its characters. If a
character is listed twice, the later entry wins. Entries with no image, a
width of 0 or less, or a rectangle that runs off their image are skipped
with a warning. The font refers to the images; it doesn't copy them.
Freeing an image removes its characters from every font.

**Syntax**
```c
int pfs_font_define(int font, int height, const pfs_glyph *glyphs, int count);
```

**Parameters**

| Parameter | Description |
|---|---|
| `font` | Font slot, 0–15. |
| `height` | Height of every character, in pixels. It's also the line spacing. |
| `glyphs` | Array of characters. |
| `count` | Number of entries. 0 clears the font (`height` and `glyphs` are then ignored). |

**Returns:** the number of characters defined, or -1 for a bad slot or
height.

**Example**
```c
pfs_image *sheet = pfs_pack_image(pack, "font");
pfs_glyph glyphs[] = {
    { 'A', sheet,  0, 0, 8 },
    { 'B', sheet,  8, 0, 8 },
    { '!', sheet, 16, 0, 4 },
    { ' ', sheet, 20, 0, 6 },
};
pfs_font_define(0, 11, glyphs, 4);
```

### pfs_font_height

A font's character height.

**Syntax**
```c
int pfs_font_height(int font);
```

**Parameters**

| Parameter | Description |
|---|---|
| `font` | Font slot. |

**Returns:** the height, or 0 if the font isn't defined.

**Example**
```c
float line2_y = 20 + pfs_font_height(0);
```

### pfs_font_write

Writes text with a font, with the top-left of the first character at
`x, y`.

* **Line breaks:** `\n`, `\r` or `\r\n` start the next line at
  `x, y + line × height`, where `line` counts from 0.
* **Per frame:** the text is shown for **this frame only**, so call it
  from `update` every frame while it should show.
* **Layering:** it's drawn on the given UI layer after that layer's
  sprites, so it sits on top of UI images. It takes the layer's
  visibility, tint and alpha.

**Syntax**
```c
int pfs_font_write(pfs_layer *layer, int font, float x, float y, const char *text);
```

**Parameters**

| Parameter | Description |
|---|---|
| `layer` | A UI layer, or `NULL` to draw on top of every UI layer. |
| `font` | Font slot. |
| `x`, `y` | Top-left of the text, in screen pixels. |
| `text` | The text. |

**Returns:** the width of the widest line, in pixels.

**Example**
```c
pfs_font_write(hud, 0, 8, 8, "PLAYER ONE\nREADY!");
```

### pfs_font_writef

Like `pfs_font_write`, but with `printf`-style formatting (up to 1023
characters).

**Syntax**
```c
int pfs_font_writef(pfs_layer *layer, int font, float x, float y, const char *fmt, ...);
```

**Parameters**

| Parameter | Description |
|---|---|
| `layer` | A UI layer, or `NULL`. |
| `font` | Font slot. |
| `x`, `y` | Top-left of the text. |
| `fmt`, `...` | Format string and values, as for `printf`. |

**Returns:** the width of the widest line, in pixels.

**Example**
```c
pfs_font_writef(hud, 0, 8, 8, "SCORE %06d", score);
```

### pfs_font_width

Measures text without drawing it: the width of its widest line. Use it to
centre or right-align text. For the height, multiply the number of lines
by `pfs_font_height`.

**Syntax**
```c
int pfs_font_width(int font, const char *text);
```

**Parameters**

| Parameter | Description |
|---|---|
| `font` | Font slot. |
| `text` | The text. |

**Returns:** the width in pixels (0 if the font isn't defined).

**Example**
```c
int w = pfs_font_width(0, "GAME OVER");
pfs_font_write(NULL, 0, (320 - w) / 2, 110, "GAME OVER");   /* centred */
```

---

## 11. Camera

There's one camera. It sits at `x, y, z` and looks down at the scene.
Turning it (`pitch`, `yaw`, `roll`) shows the layers as flat planes in 3D.

**Constants**

| Name | Value | Meaning |
|---|---|---|
| `PFS_LAYER_DEPTH` | 16 | World units between consecutive layer z values. |
| `PFS_CAMERA_Z` | 1024 | Default camera height above the z = 0 plane. |
| `PFS_ORTHOGRAPHIC` / `PFS_PERSPECTIVE` | 0 / 1 | Projection modes. |

**Camera fields** (`pfs_camera`), which you can change at any time:

| Field | Default | Meaning |
|---|---|---|
| `float x, y` | 0, 0 | The world point at the centre of the screen (when not turned). |
| `float z` | 1024 | Height. In perspective it's the real distance to the planes; in orthographic it's only the pivot for turning. |
| `float zoom` | 1 | 1 = one world pixel per screen pixel. |
| `float pitch` | 0 | Tilt; > 0 tilts the view up the screen. |
| `float yaw` | 0 | Turn; > 0 turns the view to the right. |
| `float roll` | 0 | Rotate the picture; > 0 is clockwise. |
| `projection` | `PFS_ORTHOGRAPHIC` | Or `PFS_PERSPECTIVE` (nearer things look bigger). |
| `float fov` | 0 | Perspective field of view in radians. 0 = the default, which matches the orthographic view at z = 1024. |
| `bounds_x, bounds_y, bounds_w, bounds_h` | 0 | If `bounds_w > 0`, `x, y` are kept so the straight-on view stays inside this rectangle. Set `bounds_w = 0` while turning the camera in 3D. |

When the camera looks at the scene from behind (for example spun round
past 90°):

* sprites show their mirrored backs;
* background and effect layers aren't drawn;
* the observer can appear (section 12).

### pfs_camera_get

Gives you the camera, so you can read or change its fields.

**Syntax**
```c
pfs_camera *pfs_camera_get(void);
```

**Returns:** the camera.

**Example**
```c
pfs_camera *cam = pfs_camera_get();
cam->x += (hero->x - cam->x) * 0.1f;     /* smooth follow */
cam->y += (hero->y - cam->y) * 0.1f;
```

### pfs_camera_reset_view

Puts `pitch`, `yaw` and `roll` back to 0 and `z` back to 1024. Position,
zoom, projection, field of view and bounds are left alone.

**Syntax**
```c
void pfs_camera_reset_view(void);
```

**Example**
```c
if (pfs_key_pressed(PFS_KEY_0)) pfs_camera_reset_view();
```

### pfs_camera_toggle_projection

Switches between orthographic and perspective.

**Syntax**
```c
pfs_projection pfs_camera_toggle_projection(void);
```

**Returns:** the new mode.

**Example**
```c
if (pfs_key_pressed(PFS_KEY_P)) pfs_camera_toggle_projection();
```

### pfs_camera_look_at

Turns the camera (it sets `pitch` and `yaw`) so it looks at a world point
from where it is now. The point then appears at the centre of the screen.
Position, zoom and roll are not changed.

**Syntax**
```c
int pfs_camera_look_at(float x, float y, float z);
```

**Parameters**

| Parameter | Description |
|---|---|
| `x`, `y` | World position. |
| `z` | Depth. For a point on a layer use `layer->z * PFS_LAYER_DEPTH`. |

**Returns:** 0, or -1 (nothing changed) if the point is the camera's own
position.

**Example**
```c
pfs_camera *cam = pfs_camera_get();
cam->bounds_w = 0;
cam->x = hero->x + 300;                      /* swing out to the side */
pfs_camera_look_at(hero->x, hero->y, objects->z * PFS_LAYER_DEPTH);
```

### pfs_camera_project

Where a world point appears on screen, in virtual pixels from the
top-left. It's useful for putting UI over a sprite.

**Syntax**
```c
int pfs_camera_project(float x, float y, float z, float *screen_x, float *screen_y);
```

**Parameters**

| Parameter | Description |
|---|---|
| `x`, `y`, `z` | The world point. |
| `screen_x`, `screen_y` | Receive the screen position. |

**Returns:** 0, or -1 if the point is at or behind a perspective camera.
In that case it isn't on screen and the outputs are left unchanged.

**Example**
```c
float sx, sy;
if (pfs_camera_project(enemy->x, enemy->y - 20, 0, &sx, &sy) == 0)
    pfs_font_write(hud, 0, sx - 8, sy, "!!");
```

---

## 12. Observer

The observer is one static image floating 1024 world units
(`PFS_OBSERVER_DISTANCE`) behind the camera. In normal play it's behind
the camera and never seen.

**When it shows:** only when the camera looks at the scene from behind.
It's then drawn behind the sprites, the right way round for a spin.

**How it's drawn:** it isn't lit, but scene brightness applies.

**`pfs_observer`** fields, which you can change at any time:

| Field | Default | Meaning |
|---|---|---|
| `pfs_image *image` | `NULL` | The image (the whole image is shown). `NULL` = no observer. Swap it any time. |
| `float x, y` | 0, 0 | World position of its hotspot. Set it in `update`. |
| `float hot_x, hot_y` | 0, 0 | The hotspot, in image pixels from the top-left. |
| `int visible` | 1 | 0 hides it. |

### pfs_observer_set

Sets the observer's image and hotspot. Its `x`, `y` and `visible` are
kept.

**Syntax**
```c
pfs_observer *pfs_observer_set(pfs_image *img, float hot_x, float hot_y);
```

**Parameters**

| Parameter | Description |
|---|---|
| `img` | The image, or `NULL` to remove it. |
| `hot_x`, `hot_y` | The hotspot, in image pixels. |

**Returns:** the observer.

**Example**
```c
pfs_observer_set(pfs_pack_image(pack, "observer"), 20, 39);
```

### pfs_observer_get

Gives you the observer, to move it or change its fields.

**Syntax**
```c
pfs_observer *pfs_observer_get(void);
```

**Returns:** the observer.

**Example**
```c
pfs_observer *obs = pfs_observer_get();
obs->x = hero->x;
obs->y = hero->y - 24;
```

---

## 13. Lighting

Background and sprite layers are lit:

* **Ambient light** colours everything.
* **Point lights** (up to `PFS_MAX_LIGHTS` = 32) brighten circles around
  them.

Effect and UI layers are not lit.

**`pfs_light`** fields, which you can change at any time:

| Field | Meaning |
|---|---|
| `float x, y` | World position. |
| `uint32_t color` | Colour `0xRRGGBB`. |
| `float intensity` | Brightness, roughly 0–2. |
| `float radius` | How far it reaches, in world pixels. |
| `int enabled` | 0 switches it off without freeing it. |

### pfs_set_ambient

Sets the ambient light. White at level 1 (the default) means fully lit,
so lighting has no visible effect.

**Syntax**
```c
void pfs_set_ambient(uint32_t color, float level);
```

**Parameters**

| Parameter | Description |
|---|---|
| `color` | Colour `0xRRGGBB`. |
| `level` | Brightness multiplier (0 = black). |

**Example**
```c
pfs_set_ambient(0x3040a0, 0.35f);    /* moonlit night */
```

### pfs_light_add

Adds a point light.

**Syntax**
```c
pfs_light *pfs_light_add(float x, float y, uint32_t color, float intensity, float radius);
```

**Parameters**

| Parameter | Description |
|---|---|
| `x`, `y` | World position. |
| `color` | Colour `0xRRGGBB`. |
| `intensity` | Brightness, roughly 0–2. |
| `radius` | Reach in world pixels (0 or less = 64). |

**Returns:** the light, or `NULL` if all 32 are in use.

**Example**
```c
pfs_light *lantern = pfs_light_add(hero->x, hero->y, 0xffc070, 1.1f, 96);
/* each frame: */
lantern->x = hero->x; lantern->y = hero->y;
```

### pfs_light_free

Removes a light, so its slot can be reused.

**Syntax**
```c
void pfs_light_free(pfs_light *l);
```

**Parameters**

| Parameter | Description |
|---|---|
| `l` | The light (`NULL` is ignored). |

**Example**
```c
pfs_light_free(torch);
```

---

## 14. Brightness and screen effects

**How brightness works:** every colour drawn is multiplied by it.

* `1` is normal (the default).
* `0` is black.
* Values above 1 brighten.

**Two levels:**

* **scene:** background, sprite and effect layers, and the clear colour;
* **UI:** UI layers.

Flash, shake and debug text are not affected.

### pfs_set_scene_brightness

Sets the scene brightness. Negative values count as 0.

**Syntax**
```c
void pfs_set_scene_brightness(float level);
```

**Parameters**

| Parameter | Description |
|---|---|
| `level` | 0 = black, 1 = normal. |

**Example**
```c
pfs_set_scene_brightness(0.4f);      /* dim the game behind a pause menu */
```

### pfs_set_ui_brightness

Sets the UI brightness. Negative values count as 0.

**Syntax**
```c
void pfs_set_ui_brightness(float level);
```

**Parameters**

| Parameter | Description |
|---|---|
| `level` | 0 = black, 1 = normal. |

**Example**
```c
pfs_set_ui_brightness(0.0f);         /* hide the HUD during a cut scene */
```

### pfs_set_brightness

Sets the scene and UI brightness together, for a full-screen fade.

**Syntax**
```c
void pfs_set_brightness(float level);
```

**Parameters**

| Parameter | Description |
|---|---|
| `level` | 0 = black, 1 = normal. |

**Example**
```c
fade_t += dt;                                   /* one-second fade to black */
pfs_set_brightness(fade_t < 1 ? 1 - fade_t : 0);
```

### pfs_scene_brightness

The current scene brightness.

**Syntax**
```c
float pfs_scene_brightness(void);
```

**Returns:** the level.

**Example**
```c
if (pfs_scene_brightness() == 0) start_next_level();
```

### pfs_ui_brightness

The current UI brightness.

**Syntax**
```c
float pfs_ui_brightness(void);
```

**Returns:** the level.

**Example**
```c
float b = pfs_ui_brightness();
```

### pfs_fx_flash

Flashes the whole screen with a colour that fades away.

**Syntax**
```c
void pfs_fx_flash(uint32_t color, float strength, float seconds);
```

**Parameters**

| Parameter | Description |
|---|---|
| `color` | Colour `0xRRGGBB`. |
| `strength` | Starting opacity, 0–1. |
| `seconds` | How long it takes to fade out. |

**Example**
```c
pfs_fx_flash(0xffffff, 0.8f, 0.3f);    /* lightning */
```

### pfs_fx_shake

Shakes the screen. The shake dies down over the time given.

**Syntax**
```c
void pfs_fx_shake(float pixels, float seconds);
```

**Parameters**

| Parameter | Description |
|---|---|
| `pixels` | Starting strength, in virtual pixels. |
| `seconds` | How long it lasts. |

**Example**
```c
if (pfs_sound_triggered(boom)) pfs_fx_shake(4, 0.4f);
```

---

## 15. Debug text and screenshots

### pfs_debug_text

Draws text in the engine's built-in monospace font, for debugging. It's
drawn in real window pixels with a drop shadow, on top of everything, and
isn't affected by the camera, effects or brightness. It's shown for this
frame only.

**Syntax**
```c
void pfs_debug_text(float x, float y, uint32_t color, float scale, const char *fmt, ...);
```

**Parameters**

| Parameter | Description |
|---|---|
| `x`, `y` | Top-left, in window pixels. |
| `color` | Colour `0xRRGGBB`. |
| `scale` | Size multiplier for the 8×16 font. 0 or less picks one to suit the window size. |
| `fmt`, `...` | Format string and values, as for `printf`. |

**Example**
```c
pfs_debug_text(8, 8, 0xffff00, 0, "hero %.0f,%.0f", hero->x, hero->y);
```

### pfs_screenshot

Saves the next frame shown on screen to a binary PPM image file.

**Syntax**
```c
void pfs_screenshot(const char *path);
```

**Parameters**

| Parameter | Description |
|---|---|
| `path` | The file to write. |

**Example**
```c
if (pfs_key_pressed(PFS_KEY_F12)) pfs_screenshot("shot.ppm");
```

---

## 16. Master volume

### pfs_set_master_volume

Sets the master volume for everything you hear (music and sounds), for
example the player's volume setting. It's applied last, so it **never**
affects sound trigger flags or levels: a sound triggers exactly the same
at master 0 as at master 1.

**Syntax**
```c
void pfs_set_master_volume(float volume);
```

**Parameters**

| Parameter | Description |
|---|---|
| `volume` | 0–1 (clamped); the default is 1. |

**Example**
```c
pfs_set_master_volume(options.volume / 10.0f);
```

### pfs_master_volume

The current master volume.

**Syntax**
```c
float pfs_master_volume(void);
```

**Returns:** 0–1.

**Example**
```c
pfs_font_writef(menu, 0, 100, 80, "VOLUME %d", (int)(pfs_master_volume() * 10 + 0.5f));
```

---

## 17. Music

One music track plays at a time, at normal speed. OGG Vorbis is decoded as
it plays; WAV is held as raw samples. If there's no sound device, the
commands still work but are silent.

### pfs_music_load

Loads a music file.

**Syntax**
```c
pfs_music *pfs_music_load(const char *path);
```

**Parameters**

| Parameter | Description |
|---|---|
| `path` | An `.ogg` or `.wav` file. |

**Returns:** the track, or `NULL`.

**Example**
```c
pfs_music *theme = pfs_music_load("theme.ogg");
```

### pfs_music_load_memory

Loads music from a file that's already in memory.

**Syntax**
```c
pfs_music *pfs_music_load_memory(const void *data, size_t size, int copy);
```

**Parameters**

| Parameter | Description |
|---|---|
| `data` | The file's bytes. |
| `size` | Number of bytes. |
| `copy` | 1 = copy the data (you may free yours). 0 = use it in place; it must then stay valid until the track is freed. |

**Returns:** the track, or `NULL`.

**Example**
```c
pfs_music *m = pfs_music_load_memory(ogg_bytes, ogg_size, 1);
```

### pfs_music_free

Frees a track, stopping it first if it's playing. Don't free tracks that
belong to a pack.

**Syntax**
```c
void pfs_music_free(pfs_music *m);
```

**Parameters**

| Parameter | Description |
|---|---|
| `m` | The track (`NULL` is ignored). |

**Example**
```c
pfs_music_free(theme);
```

### pfs_music_play

Plays a track from the start, replacing whatever was playing.

**Syntax**
```c
void pfs_music_play(pfs_music *m, int loop);
```

**Parameters**

| Parameter | Description |
|---|---|
| `m` | The track. |
| `loop` | 1 = repeat forever, 0 = play once. |

**Example**
```c
pfs_music_play(pfs_pack_music(pack, "theme"), 1);
```

### pfs_music_stop

Stops the music.

**Syntax**
```c
void pfs_music_stop(void);
```

**Example**
```c
if (game_over) pfs_music_stop();
```

### pfs_music_playing

Whether music is playing.

**Syntax**
```c
int pfs_music_playing(void);
```

**Returns:** 1 while a track plays, otherwise 0.

**Example**
```c
if (!pfs_music_playing()) pfs_music_play(next_track, 0);
```

### pfs_music_current

The track that's playing (or was last started).

**Syntax**
```c
pfs_music *pfs_music_current(void);
```

**Returns:** the track, or `NULL`.

**Example**
```c
if (pfs_music_current() != boss_theme) pfs_music_play(boss_theme, 1);
```

### pfs_music_set_volume

Sets the music volume. The final volume is music volume × master volume.

**Syntax**
```c
void pfs_music_set_volume(float volume);
```

**Parameters**

| Parameter | Description |
|---|---|
| `volume` | 0–1; the default is 1. |

**Example**
```c
pfs_music_set_volume(0.7f);
```

### pfs_music_volume

The music volume.

**Syntax**
```c
float pfs_music_volume(void);
```

**Returns:** 0–1.

**Example**
```c
pfs_music_set_volume(fminf(1.0f, pfs_music_volume() + 0.1f));
```

### pfs_music_position

How far into the current track playback is, in seconds. It wraps when
looping.

**Syntax**
```c
double pfs_music_position(void);
```

**Returns:** seconds.

**Example**
```c
if (pfs_music_position() > 32.0) start_chorus_effects();
```

### pfs_music_position_samples

How far into the current track playback is, in sample frames at the
track's own sample rate.

**Syntax**
```c
uint64_t pfs_music_position_samples(void);
```

**Returns:** sample frames.

**Example**
```c
uint64_t beat = pfs_music_position_samples() / (44100 / 2);   /* 120 bpm at 44.1 kHz */
```

### pfs_music_length

The length of a track.

**Syntax**
```c
double pfs_music_length(const pfs_music *m);
```

**Parameters**

| Parameter | Description |
|---|---|
| `m` | The track, or `NULL` for the current one. |

**Returns:** seconds.

**Example**
```c
double left = pfs_music_length(NULL) - pfs_music_position();
```

### pfs_music_seek

Jumps the current track to a point, given in seconds. The track keeps
playing from there. The jump is practically instant:
* A WAV track is already in memory.
* An OGG track seeks inside the file in well under a millisecond.

Anything already queued for the old point is thrown away, so the new
point is heard from the next mix block. That's within about 20 ms, the
same delay as starting a track. `pfs_music_position` reports the new
point at once.

**Syntax**
```c
void pfs_music_seek(double seconds);
```

**Parameters**

| Parameter | Description |
|---|---|
| `seconds` | Where to go. Negative means the start. Past the end, a looping track wraps round (a 10 s loop sent to 12 s plays from 2 s) and a non-looping one ends. |

With no track playing, the call is ignored.

**Example**
```c
pfs_music_play(theme, 1);
pfs_music_seek(32.0);              /* start at the chorus */
```

### pfs_music_seek_samples

The same as `pfs_music_seek`, but the point is a sample frame at the
track's own rate. Use it for sample-exact points, such as cue points
measured in an audio editor.

**Syntax**
```c
void pfs_music_seek_samples(uint64_t sample);
```

**Parameters**

| Parameter | Description |
|---|---|
| `sample` | The sample frame to go to (0 = the start). Past the end, it wraps or ends as for `pfs_music_seek`. |

**Example**
```c
pfs_music_seek_samples(1411200);   /* 32 s into a 44100 Hz track */
```

### pfs_music_sample_rate

A track's own sample rate.

**Syntax**
```c
int pfs_music_sample_rate(const pfs_music *m);
```

**Parameters**

| Parameter | Description |
|---|---|
| `m` | The track, or `NULL` for the current one. |

**Returns:** Hz (e.g. 44100).

**Example**
```c
int rate = pfs_music_sample_rate(theme);
```

### pfs_music_level

How loud the music's own waveform is right now: the peak, 0–1. It's not
affected by the volume settings. Use it to drive effects from the music.

**Syntax**
```c
float pfs_music_level(void);
```

**Returns:** 0–1.

**Example**
```c
if (pfs_music_level() > 0.9f) pfs_fx_flash(0xffffff, 0.2f, 0.1f);   /* flash on the drums */
```

---

## 18. Sound effects

A sound is a short WAV or OGG sample, decoded into memory when it's
loaded.

* **Playing:** each play starts a new instance, so a sound can overlap
  itself. Up to `PFS_SOUND_VOICES` (32) instances of all sounds can play
  at once; past that, the oldest one-shot is cut off to make room.
* **Settings belong to the sound:** volume, stopping, the trigger level
  and the trigger flag apply to all of its playing instances.
* **No sound device:** the commands still work, but are silent and flags
  never trigger.

### pfs_sound_load

Loads a sound file.

**Syntax**
```c
pfs_sound *pfs_sound_load(const char *path);
```

**Parameters**

| Parameter | Description |
|---|---|
| `path` | A `.wav` or `.ogg` file. |

**Returns:** the sound, or `NULL`.

**Example**
```c
pfs_sound *jump = pfs_sound_load("jump.wav");
```

### pfs_sound_load_memory

Loads a sound from a file that's already in memory. The data is decoded
at once, so you may free yours afterwards.

**Syntax**
```c
pfs_sound *pfs_sound_load_memory(const void *data, size_t size);
```

**Parameters**

| Parameter | Description |
|---|---|
| `data` | The file's bytes. |
| `size` | Number of bytes. |

**Returns:** the sound, or `NULL`.

**Example**
```c
size_t n;
const void *wav = pfs_pack_data(pack, "extra_wav", &n);
pfs_sound *extra = pfs_sound_load_memory(wav, n);
```

### pfs_sound_free

Frees a sound, stopping it first. Don't free sounds that belong to a pack.

**Syntax**
```c
void pfs_sound_free(pfs_sound *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound (`NULL` is ignored). |

**Example**
```c
pfs_sound_free(jump);
```

### pfs_sound_play

Starts playing a new instance of a sound.

**Syntax**
```c
int pfs_sound_play(pfs_sound *s, int loop);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound. |
| `loop` | 1 = repeat the whole sample until stopped, 0 = play once. |

**Returns:** 0, or -1 if `s` is `NULL`.

**Example**
```c
if (pfs_button_pressed(PFS_BTN_A)) pfs_sound_play(jump, 0);
```

### pfs_sound_stop

Stops every playing instance of a sound.

**Syntax**
```c
void pfs_sound_stop(pfs_sound *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound. |

**Example**
```c
pfs_sound_stop(engine_hum);
```

### pfs_sound_stop_all

Stops every sound (the music keeps playing).

**Syntax**
```c
void pfs_sound_stop_all(void);
```

**Example**
```c
if (paused) pfs_sound_stop_all();
```

### pfs_sound_playing

How many instances of a sound are playing.

**Syntax**
```c
int pfs_sound_playing(const pfs_sound *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound. |

**Returns:** the number of instances (0 = silent).

**Example**
```c
if (!pfs_sound_playing(alarm)) pfs_sound_play(alarm, 1);
```

### pfs_sound_set_volume

Sets a sound's volume. It applies straight away to all its instances. The
final volume is sound volume × master volume.

**Syntax**
```c
void pfs_sound_set_volume(pfs_sound *s, float volume);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound. |
| `volume` | 0–1; the default is 1. |

**Example**
```c
pfs_sound_set_volume(footsteps, 0.4f);
```

### pfs_sound_volume

A sound's volume.

**Syntax**
```c
float pfs_sound_volume(const pfs_sound *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound. |

**Returns:** 0–1.

**Example**
```c
pfs_sound_set_volume(hum, pfs_sound_volume(hum) * 0.95f);   /* fade it out */
```

### pfs_sound_set_trigger

Sets a sound's trigger level, which turns its trigger flag on.

**When it triggers:** each frame, the engine checks whether any part of
the sample played since the previous frame, multiplied by the sound's
volume, reached the level. If it did, `pfs_sound_triggered` returns 1 for
that frame.

**Scale:** full scale is 1. For example, a 16-bit value is divided by
32768.

**Master volume** has no effect on it.

**Timing:** sound is mixed slightly ahead of being heard, so a flag may
arrive a frame or two early.

**Syntax**
```c
void pfs_sound_set_trigger(pfs_sound *s, float level);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound. |
| `level` | 0–1. 0 or less turns the flag off (the default). |

**Example**
```c
pfs_sound_set_trigger(boom, 0.7f);
```

### pfs_sound_trigger

A sound's trigger level.

**Syntax**
```c
float pfs_sound_trigger(const pfs_sound *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound. |

**Returns:** the level (0 = off).

**Example**
```c
if (pfs_sound_trigger(boom) <= 0) pfs_sound_set_trigger(boom, 0.7f);
```

### pfs_sound_triggered

Whether a sound's trigger flag is set this frame. It's cleared again at
the start of the next frame.

**Syntax**
```c
int pfs_sound_triggered(const pfs_sound *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound. |

**Returns:** 1 if the flag is set this frame, otherwise 0.

**Example**
```c
if (pfs_sound_triggered(boom)) {
    pfs_fx_shake(4, 0.4f);
    pfs_fx_flash(0xffd0a0, 0.35f, 0.15f);
}
```

### pfs_sound_level

The loudest point a sound reached this frame (× its volume, before master
volume).

**Syntax**
```c
float pfs_sound_level(const pfs_sound *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound. |

**Returns:** 0–1.

**Example**
```c
torch->intensity = 0.5f + pfs_sound_level(crackle);   /* light pulses with the sound */
```

### pfs_sound_length

A sound's length.

**Syntax**
```c
double pfs_sound_length(const pfs_sound *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound. |

**Returns:** seconds.

**Example**
```c
cooldown = pfs_sound_length(spell);
```

### pfs_sound_sample_rate

A sound file's own sample rate.

**Syntax**
```c
int pfs_sound_sample_rate(const pfs_sound *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound. |

**Returns:** Hz.

**Example**
```c
printf("%d Hz\n", pfs_sound_sample_rate(jump));
```

### pfs_sound_channels

How many channels a sound file has.

**Syntax**
```c
int pfs_sound_channels(const pfs_sound *s);
```

**Parameters**

| Parameter | Description |
|---|---|
| `s` | The sound. |

**Returns:** 1 = mono, 2 = stereo.

**Example**
```c
if (pfs_sound_channels(jump) == 2) printf("stereo\n");
```

---

## 19. Asset packs

A pack is one file, built by the packer tool (section 20). It holds
images, frame sets, music, sounds and raw data, each looked up by name.

* **Loading:** the whole file is read once, images go to the graphics
  card, and sounds are decoded. Music streams from the pack's memory.
* **Ownership:** everything a pack hands out belongs to the pack until
  `pfs_pack_free`. Don't free those items yourself.

### pfs_pack_load

Loads a pack file.

**Syntax**
```c
pfs_pack *pfs_pack_load(const char *path);
```

**Parameters**

| Parameter | Description |
|---|---|
| `path` | The `.pfs` file. |

**Returns:** the pack, or `NULL` (with a message) if it can't be read or
isn't a valid pack.

**Example**
```c
pfs_pack *pack = pfs_pack_load("bin/game.pfs");
if (!pack) return -1;              /* from init: stops the engine */
```

### pfs_pack_load_memory

Loads a pack that is already in memory. Usually that's a pack compiled
into the game, so no `.pfs` file has to ship with it (see section 20,
`pfs_pack <manifest> <out.c>`). It works exactly like `pfs_pack_load`.

**Syntax**
```c
pfs_pack *pfs_pack_load_memory(const void *data, size_t size);
```

**Parameters**

| Parameter | Description |
|---|---|
| `data` | The pack's bytes: the whole `.pfs` file. Nothing is copied, so they must stay valid and unchanged until `pfs_pack_free`. A compiled-in array always is. |
| `size` | The number of bytes. |

**Returns:** the pack, or `NULL` (with a message) if the bytes aren't a
valid pack.

**Example**
```c
#include "game_pack.h"             /* made by pfs_pack from the manifest */

pfs_pack *pack = pfs_pack_load_memory(game_pack, game_pack_size);
if (!pack) return -1;
```

### pfs_pack_free

Frees a pack and everything in it (images, frame sets, music, sounds).
Remove anything that uses them first.

**Syntax**
```c
void pfs_pack_free(pfs_pack *p);
```

**Parameters**

| Parameter | Description |
|---|---|
| `p` | The pack (`NULL` is ignored). |

**Example**
```c
pfs_pack_free(level1_pack);
```

### pfs_pack_image

Finds an image in a pack.

**Syntax**
```c
pfs_image *pfs_pack_image(pfs_pack *p, const char *name);
```

**Parameters**

| Parameter | Description |
|---|---|
| `p` | The pack. |
| `name` | The name given in the manifest. |

**Returns:** the image, or `NULL` if there's none by that name.

**Example**
```c
pfs_image *ground = pfs_pack_image(pack, "ground");
```

### pfs_pack_frames

Finds a frame set in a pack.

**Syntax**
```c
const pfs_frame *pfs_pack_frames(pfs_pack *p, const char *name, int *count);
```

**Parameters**

| Parameter | Description |
|---|---|
| `p` | The pack. |
| `name` | The set's name. |
| `count` | Receives the number of frames (0 if not found). May be `NULL`. |

**Returns:** the frames, or `NULL`.

**Example**
```c
int n;
const pfs_frame *walk = pfs_pack_frames(pack, "hero_down", &n);
pfs_sprite *hero = pfs_sprite_new(objects, walk, n);
```

### pfs_pack_music

Finds a music track in a pack.

**Syntax**
```c
pfs_music *pfs_pack_music(pfs_pack *p, const char *name);
```

**Parameters**

| Parameter | Description |
|---|---|
| `p` | The pack. |
| `name` | The track's name. |

**Returns:** the track, or `NULL`.

**Example**
```c
pfs_music_play(pfs_pack_music(pack, "theme"), 1);
```

### pfs_pack_sound

Finds a sound in a pack.

**Syntax**
```c
pfs_sound *pfs_pack_sound(pfs_pack *p, const char *name);
```

**Parameters**

| Parameter | Description |
|---|---|
| `p` | The pack. |
| `name` | The sound's name. |

**Returns:** the sound, or `NULL`.

**Example**
```c
pfs_sound *chime = pfs_pack_sound(pack, "chime");
```

### pfs_pack_sound_count

How many sounds a pack holds.

**Syntax**
```c
int pfs_pack_sound_count(pfs_pack *p);
```

**Parameters**

| Parameter | Description |
|---|---|
| `p` | The pack. |

**Returns:** the number of sounds.

**Example**
```c
for (int i = 0; i < pfs_pack_sound_count(pack); i++)
    pfs_sound_set_volume(pfs_pack_sound_at(pack, i), 0.8f);
```

### pfs_pack_sound_at

Gets a sound by its number, for games that prefer numbered sound banks to
names. Sounds are numbered 0, 1, 2… in the order the manifest lists them.

**Syntax**
```c
pfs_sound *pfs_pack_sound_at(pfs_pack *p, int index);
```

**Parameters**

| Parameter | Description |
|---|---|
| `p` | The pack. |
| `index` | The sound's number, from 0. |

**Returns:** the sound, or `NULL` if out of range.

**Example**
```c
pfs_sound_play(pfs_pack_sound_at(pack, 1), 0);   /* the second sound listed */
```

### pfs_pack_data

Gets the raw bytes of a `data` entry (any file stored as it is: levels,
text, extra images and so on).

**Syntax**
```c
const void *pfs_pack_data(pfs_pack *p, const char *name, size_t *size);
```

**Parameters**

| Parameter | Description |
|---|---|
| `p` | The pack. |
| `name` | The entry's name. |
| `size` | Receives the size in bytes. |

**Returns:** the bytes (owned by the pack), or `NULL`.

**Example**
```c
size_t n;
const char *level = pfs_pack_data(pack, "level1", &n);
load_level(level, n);
```

---

## 20. The asset packer tool

`pfs_pack` is a command-line program that builds a pack from a manifest,
a text file listing the assets. CMake runs it automatically for the demo.
Full details are in `docs/ASSETS.md`.

**Syntax**
```bash
pfs_pack <manifest> <output.pfs>
pfs_pack [--symbol <name>] <manifest> <output.c>
pfs_pack --list <pack.pfs>
```

**Parameters**

| Parameter | Description |
|---|---|
| `<manifest>` | The manifest to build from. |
| `<output.pfs>` | The pack file to write. |
| `<output.c>` | Write the same pack as C source instead, to compile into the game: `<output.c>` holds the bytes and `<output.h>` (written beside it) declares `const unsigned char <name>[]` and `const size_t <name>_size`. Load it with `pfs_pack_load_memory`. |
| `--symbol <name>` | The C name for the array. Default: the output file name, e.g. `game_pack.c` → `game_pack`. |
| `--list <pack.pfs>` | Show every entry in a pack, with its type, size and details. |

**Example**
```bash
./bin/pfs_pack assets/game.manifest bin/game.pfs
./bin/pfs_pack assets/game.manifest build/game_pack.c
./bin/pfs_pack --list bin/game.pfs
```

In CMake, `pfs_add_pack` builds a `.pfs` file and
`pfs_add_embedded_pack` builds the C version as a library to link (see
`docs/ASSETS.md`).

**Manifest rules:**

* One directive per line.
* `#` starts a comment.
* File paths are relative to the manifest.
* Names are up to 39 characters.

The packer checks everything and stops at the first problem with
`file:line: message`.

| Directive | Meaning |
|---|---|
| `image <name> <file> [repeat] [smooth]` | A PNG, BMP or TGA image. `repeat` is needed for tiling layers; `smooth` turns on bilinear filtering. |
| `frame <set> <image> <x> <y> <w> <h> <hot_x> <hot_y>` | Adds one frame to frame set `<set>`: a rectangle on `<image>` plus its hotspot. |
| `grid <set> <image> <cw> <ch> <hot_x> <hot_y> <col,row>...` | Adds frames cut from a grid of `cw`×`ch` cells, in the order listed. Every frame gets the same hotspot. |
| `music <name> <file>` | An OGG Vorbis (recommended) or WAV music track. |
| `sound <name> <file>` | A WAV or OGG sound effect. Sounds are numbered in the order listed. |
| `data <name> <file>` | Any file, stored as it is. |

**Example manifest**
```text
image  sheet   sheet.png
image  ground  ground.png  repeat
image  font    font.png
grid   hero    sheet  16 16  8 15  0,0 1,0 0,0 2,0
frame  tree    sheet  64 0  16 19  8 18
music  theme   theme.ogg
sound  chime   chime.wav
```

---

## 21. Command index

| Command | Section |
|---|---|
| `pfs_base_path` | [2](#2-lifecycle-and-window) |
| `pfs_button_down` | [3](#3-input) |
| `pfs_button_pressed` | [3](#3-input) |
| `pfs_camera_get` | [11](#11-camera) |
| `pfs_camera_look_at` | [11](#11-camera) |
| `pfs_camera_project` | [11](#11-camera) |
| `pfs_camera_reset_view` | [11](#11-camera) |
| `pfs_camera_toggle_projection` | [11](#11-camera) |
| `pfs_canvas_art` | [6](#6-canvas) |
| `pfs_canvas_fill` | [6](#6-canvas) |
| `pfs_canvas_free` | [6](#6-canvas) |
| `pfs_canvas_new` | [6](#6-canvas) |
| `pfs_canvas_set` | [6](#6-canvas) |
| `pfs_canvas_to_image` | [6](#6-canvas) |
| `pfs_debug_text` | [15](#15-debug-text-and-screenshots) |
| `pfs_default_config` | [2](#2-lifecycle-and-window) |
| `pfs_font_define` | [10](#10-image-fonts) |
| `pfs_font_height` | [10](#10-image-fonts) |
| `pfs_font_width` | [10](#10-image-fonts) |
| `pfs_font_write` | [10](#10-image-fonts) |
| `pfs_font_writef` | [10](#10-image-fonts) |
| `pfs_fps` | [2](#2-lifecycle-and-window) |
| `pfs_frame_count` | [2](#2-lifecycle-and-window) |
| `pfs_fullscreen` | [2](#2-lifecycle-and-window) |
| `pfs_fx_flash` | [14](#14-brightness-and-screen-effects) |
| `pfs_fx_shake` | [14](#14-brightness-and-screen-effects) |
| `pfs_image_create` | [4](#4-images) |
| `pfs_image_free` | [4](#4-images) |
| `pfs_image_height` | [4](#4-images) |
| `pfs_image_load` | [4](#4-images) |
| `pfs_image_load_memory` | [4](#4-images) |
| `pfs_image_paint_circle` | [5](#5-painting) |
| `pfs_image_paint_sprite` | [5](#5-painting) |
| `pfs_image_pixel` | [4](#4-images) |
| `pfs_image_width` | [4](#4-images) |
| `pfs_key_down` | [3](#3-input) |
| `pfs_key_pressed` | [3](#3-input) |
| `pfs_layer_background` | [7](#7-layers) |
| `pfs_layer_effect` | [7](#7-layers) |
| `pfs_layer_free` | [7](#7-layers) |
| `pfs_layer_image_point` | [5](#5-painting) |
| `pfs_layer_paint_circle` | [5](#5-painting) |
| `pfs_layer_paint_sprite` | [5](#5-painting) |
| `pfs_layer_sprites` | [7](#7-layers) |
| `pfs_layer_ui` | [7](#7-layers) |
| `pfs_light_add` | [13](#13-lighting) |
| `pfs_light_free` | [13](#13-lighting) |
| `pfs_master_volume` | [16](#16-master-volume) |
| `pfs_music_current` | [17](#17-music) |
| `pfs_music_free` | [17](#17-music) |
| `pfs_music_length` | [17](#17-music) |
| `pfs_music_level` | [17](#17-music) |
| `pfs_music_load` | [17](#17-music) |
| `pfs_music_load_memory` | [17](#17-music) |
| `pfs_music_play` | [17](#17-music) |
| `pfs_music_playing` | [17](#17-music) |
| `pfs_music_position` | [17](#17-music) |
| `pfs_music_position_samples` | [17](#17-music) |
| `pfs_music_seek` | [17](#17-music) |
| `pfs_music_seek_samples` | [17](#17-music) |
| `pfs_music_sample_rate` | [17](#17-music) |
| `pfs_music_set_volume` | [17](#17-music) |
| `pfs_music_stop` | [17](#17-music) |
| `pfs_music_volume` | [17](#17-music) |
| `pfs_observer_get` | [12](#12-observer) |
| `pfs_observer_set` | [12](#12-observer) |
| `pfs_pack_data` | [19](#19-asset-packs) |
| `pfs_pack_frames` | [19](#19-asset-packs) |
| `pfs_pack_free` | [19](#19-asset-packs) |
| `pfs_pack_image` | [19](#19-asset-packs) |
| `pfs_pack_load` | [19](#19-asset-packs) |
| `pfs_pack_load_memory` | [19](#19-asset-packs) |
| `pfs_pack_music` | [19](#19-asset-packs) |
| `pfs_pack_sound` | [19](#19-asset-packs) |
| `pfs_pack_sound_at` | [19](#19-asset-packs) |
| `pfs_pack_sound_count` | [19](#19-asset-packs) |
| `pfs_pad_axis` | [3](#3-input) |
| `pfs_pad_connected` | [3](#3-input) |
| `pfs_pad_deadzone` | [3](#3-input) |
| `pfs_pad_name` | [3](#3-input) |
| `pfs_pad_set_deadzone` | [3](#3-input) |
| `pfs_quit` | [2](#2-lifecycle-and-window) |
| `pfs_run` | [2](#2-lifecycle-and-window) |
| `pfs_scene_brightness` | [14](#14-brightness-and-screen-effects) |
| `pfs_screenshot` | [15](#15-debug-text-and-screenshots) |
| `pfs_set_ambient` | [13](#13-lighting) |
| `pfs_set_brightness` | [14](#14-brightness-and-screen-effects) |
| `pfs_set_fullscreen` | [2](#2-lifecycle-and-window) |
| `pfs_set_master_volume` | [16](#16-master-volume) |
| `pfs_set_scene_brightness` | [14](#14-brightness-and-screen-effects) |
| `pfs_set_ui_brightness` | [14](#14-brightness-and-screen-effects) |
| `pfs_sound_channels` | [18](#18-sound-effects) |
| `pfs_sound_free` | [18](#18-sound-effects) |
| `pfs_sound_length` | [18](#18-sound-effects) |
| `pfs_sound_level` | [18](#18-sound-effects) |
| `pfs_sound_load` | [18](#18-sound-effects) |
| `pfs_sound_load_memory` | [18](#18-sound-effects) |
| `pfs_sound_play` | [18](#18-sound-effects) |
| `pfs_sound_playing` | [18](#18-sound-effects) |
| `pfs_sound_sample_rate` | [18](#18-sound-effects) |
| `pfs_sound_set_trigger` | [18](#18-sound-effects) |
| `pfs_sound_set_volume` | [18](#18-sound-effects) |
| `pfs_sound_stop` | [18](#18-sound-effects) |
| `pfs_sound_stop_all` | [18](#18-sound-effects) |
| `pfs_sound_trigger` | [18](#18-sound-effects) |
| `pfs_sound_triggered` | [18](#18-sound-effects) |
| `pfs_sound_volume` | [18](#18-sound-effects) |
| `pfs_sprite_box` | [8](#8-sprites) |
| `pfs_sprite_free` | [8](#8-sprites) |
| `pfs_sprite_new` | [8](#8-sprites) |
| `pfs_sprite_overlap` | [8](#8-sprites) |
| `pfs_sprite_play` | [8](#8-sprites) |
| `pfs_time` | [2](#2-lifecycle-and-window) |
| `pfs_toggle_fullscreen` | [2](#2-lifecycle-and-window) |
| `pfs_ui_brightness` | [14](#14-brightness-and-screen-effects) |
| `pfs_ui_image` | [9](#9-ui-images) |
| `pfs_ui_image_set` | [9](#9-ui-images) |
| `pfs_window_size` | [2](#2-lifecycle-and-window) |
