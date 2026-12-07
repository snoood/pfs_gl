# pfs_gl engine guide

How the engine is put together, how a frame gets to the screen, and how
to write a game against it. This document tracks the code: if you change
behaviour, update the matching section. For a reference entry for every
command (syntax, parameters, example), see `docs/MANUAL.md` (also
`docs/MANUAL.pdf`).

![walk demo](images/walk_demo.png)

*`demo_walk` at dusk: tiled ground (background layer), trees, rocks, gems
and the player (one y-sorted sprite layer), lantern + gem point lights,
drifting cloud shadows (effect layer), gem counter (UI layer), debug
text and the music readout. Everything is loaded from one asset pack.*

---

## 1. Building and running

Requirements: a C99 compiler, CMake ≥ 3.16, SDL2 development files, and
a GPU/driver with OpenGL 3.3 core. There are no other dependencies: you
don't need OpenGL headers or a GL import library at build time (see §8),
and PNG/OGG decoding comes from the vendored `stb` files in
`third_party/`.

```bash
cmake -S . -B build
cmake --build build -j
./bin/demo_walk
```

Executables are written to `bin/`, along with packs built from demo
manifests (`bin/walk.pfs`). The engine is a static library (`libpfs.a`)
that games link against. The asset packer (`bin/pfs_pack`) is described
in [ASSETS.md](ASSETS.md).

### Automated tests

```bash
ctest --test-dir build
```

`tests/test_engine.c` checks pack loading and music playback: looping,
stopping, position and sample counts, volume vs. level, WAV and OGG. It
runs headless with SDL's `offscreen` video and `disk` audio drivers, so
it needs no display or speakers.

| Test | Needs GPU | What it checks |
|---|---|---|
| `engine` | yes (label `gpu`) | pack loading, music playback |
| `pad` | yes (label `gpu`) | gamepad buttons, sticks, triggers, dead zone and unplugging, using an SDL virtual controller |
| `pack_build` | no | packer builds the demo pack from its manifest |
| `pack_list` | no | `pfs_pack --list` reads the pack back |
| `pack_rejects_bad_frame` | no | packer rejects a frame outside its image |

`ctest --test-dir build -LE gpu` runs only the tests that need no OpenGL.

CMake options: `-DPFS_WERROR=ON` treats warnings as errors (CI uses it on
Linux); `-DPFS_TEST_VIDEO_DRIVER=x11` runs the GPU test on an X display
instead of SDL's `offscreen` driver.

### Continuous integration

`.github/workflows/build.yml` builds and tests on every push and pull
request:

| Platform | Compiler | Tests |
|---|---|---|
| Linux (Ubuntu 24.04) | gcc and clang, warnings as errors | all, with the GPU test on a virtual X display using Mesa's software OpenGL |
| Windows (x64) | MSVC (Visual Studio 2022), SDL2 dev package from libsdl.org | all except `gpu` |
| macOS (Apple Silicon) | Apple clang, SDL2 from Homebrew | all except `gpu` |

CI machines for Windows and macOS have no usable OpenGL 3.3, so the
rendering test runs on Linux only; manual testing covers the real GPUs.
Each run uploads its `bin/` folder as a downloadable artifact. The
Windows one includes `SDL2.dll` and runs as-is. The macOS one needs SDL2
installed (`brew install sdl2`).

### Building on Windows

Install Visual Studio (with C++), CMake, and the SDL2 development package
for Visual C++ (`SDL2-devel-2.32.10-VC.zip` from the SDL releases page).
Then:

```bat
cmake -S . -B build -DSDL2_DIR=C:\path\to\SDL2-2.32.10\cmake
cmake --build build --config Release
bin\demo_walk.exe
```

`SDL2.dll` is copied next to the executables automatically.

### Building on macOS

```bash
brew install sdl2 cmake
cmake -S . -B build && cmake --build build -j && ./bin/demo_walk
```

### Testing hooks

| Environment variable | Effect |
|---|---|
| `PFS_MAX_FRAMES=N` | Quit cleanly after N frames |
| `PFS_SCREENSHOT=file.ppm` | Save the final frame (used with `PFS_MAX_FRAMES`) |
| `SDL_VIDEODRIVER=offscreen` | (SDL) render without opening a visible window |
| `SDL_AUDIODRIVER=disk` | (SDL) write mixed audio to `SDL_DISKAUDIOFILE` instead of the speakers |

Example: a headless smoke test that writes a screenshot:

```bash
SDL_VIDEODRIVER=offscreen PFS_MAX_FRAMES=120 PFS_SCREENSHOT=/tmp/shot.ppm ./bin/demo_walk --auto
```

---

## 2. Source layout

```
include/pfs/pfs.h        public API (the only header a game includes)
src/pfs_core.c           pfs_run(): lifecycle + main loop + timing
src/pfs_platform_sdl.c   SDL platform layer: window, GL context, events,
                         keyboard, gamepad, clock, file reading
src/pfs_audio_sdl.c      audio device, music player, sound effects + trigger flags
src/pfs_gl.h / .c        tiny built-in OpenGL 3.3 function loader
src/pfs_render.c         render pipeline, batched quad renderer, shader
src/pfs_scene.c          layers, sprites, animation, camera clamp, lights
src/pfs_camera.c         camera matrices (ortho/perspective), look_at, reset_view, project
src/pfs_image.c          GPU images (create / load PNG, BMP, TGA), canvas
src/pfs_pack.c           loading .pfs asset packs
src/pfs_pack_format.h    the pack file layout (shared with the packer)
src/pfs_stb.c            compiles the vendored stb_image / stb_vorbis
src/pfs_fx.c             screen flash and shake
src/pfs_text.c           built-in debug font + per-frame text queue
src/pfs_font.c           image fonts + their per-frame text queue
src/pfs_debug_font.h     generated 8x16 font bitmap (tools/gen_debug_font.py)
src/pfs_math.h           4x4 matrix helpers
src/pfs_internal.h       engine-private shared state (`G`)
demos/walk/main.c        the first demo
demos/walk/assets/       its PNGs, OGG music, manifest + generator scripts
game/pfs/                the game: main.c/.h, pfs.manifest, assets/, own CMakeLists.txt
tools/pfs_pack/          the asset packer (see ASSETS.md)
tools/gen_debug_font.py  regenerates pfs_debug_font.h from a TTF
tests/test_engine.c      automated tests (ctest)
tests/test_pad.c         gamepad tests with a virtual controller (ctest)
third_party/stb/         stb_image.h v2.30, stb_vorbis.c v1.22 (public domain)
```

The engine keeps a single global state struct (`G` in `pfs_core.c`). That
fits the "one game, one screen" model of the consoles we're imitating and
keeps the API free of context pointers.

---

## 3. Lifecycle

A game supplies three callbacks and calls `pfs_run()`:

```c
#include "pfs/pfs.h"

static int  my_init(void *user)            { /* build images, layers, sprites */ return 0; }
static void my_update(void *user, float dt){ /* input, movement, collisions   */ }

int main(void)
{
    pfs_config cfg = pfs_default_config();   /* 320x240 (4:3), x3 window, 60 fps */
    cfg.title = "my game";
    pfs_callbacks cb = { my_init, my_update, NULL /* shutdown */ };
    return pfs_run(&cfg, &cb, NULL);
}
```

`pfs_run()` performs the three phases from the brief:

1. **Initialisation / asset loading** – SDL window, OpenGL context, GL
   function loading, renderer resources, audio device, empty scene; then
   your `init()`, which typically loads a pack and builds the scene.
2. **Main loop** – once per frame:
   1. poll window events, keyboard and gamepad;
   2. call your `update(dt)` – game logic, collisions, triggering effects;
   3. engine tick – advance sprite animations and effect timers, clamp the
      camera to its bounds;
   4. render the frame (§5) and swap;
   5. sleep until the next frame is due.
3. **Clean exit** – when `pfs_quit()` is called or the window is closed:
   your `shutdown()`, then every layer, sprite, pack, music track, image
   and GL object is freed, and the audio device and window are closed.

### Window and full screen

The window opens at `virtual size × window_scale` (960×720 by default)
and can be resized freely. The game is always drawn at the virtual
resolution and scaled by the largest whole number that fits, centred
with black bars, so pixels stay crisp.

Full screen is *borderless desktop* full screen: the window covers its
monitor at the desktop's resolution. There's no video mode change, so
switching is instant and doesn't upset other windows or the monitor. On a
1920×1080 screen a 320×240 game is drawn at ×4 (1280×960) with bars
around it. The mouse cursor is hidden while full screen, and switching
back restores the previous window size and position.

```c
cfg.fullscreen = 1;            /* start full screen (default 0)            */
pfs_toggle_fullscreen();       /* flip; returns the new state (1 = full)    */
pfs_set_fullscreen(0);         /* set; returns 0, or -1 if it failed        */
if (pfs_fullscreen()) ...      /* query                                     */
```

The engine binds no key for it, so the game chooses. The walk demo uses
**F11** and **Alt+Enter**:

```c
if (pfs_key_pressed(PFS_KEY_F11) ||
    (pfs_key_pressed(PFS_KEY_RETURN) && (pfs_key_down(PFS_KEY_LALT) || pfs_key_down(PFS_KEY_RALT))))
    pfs_toggle_fullscreen();
```

`pfs_window_size()` returns the drawable size in pixels, full screen or
not.

### Timing

`update()` always receives a fixed `dt = 1 / target_fps`. The loop keeps a
running deadline and sleeps until it (coarse `SDL_Delay` followed by a
short spin for accuracy). With vsync on, the buffer swap usually provides
the pacing and the sleep is near zero. If the game falls more than 250 ms
behind, the deadline resyncs rather than trying to catch up.

---

## 4. The scene model

### Coordinates

* **World / scene**: pixels, origin top-left, +y down. The camera decides
  which part is visible.
* **UI**: virtual-screen pixels (default 320×240, 4:3), origin top-left.
* **Debug text**: real window pixels.

The scene is drawn at the **virtual resolution** into an off-screen
buffer, then scaled up to the window with nearest-neighbour filtering.
This gives crisp, uniformly sized pixels at any window size, the way an
old console looks on a modern display.

### Images and the canvas

`pfs_image` is a GPU texture. Normally images come from an asset pack
(§10). They can also be loaded directly or created from memory:

```c
pfs_image *img = pfs_image_load("hero.png", flags);       /* PNG, BMP, TGA */
pfs_image *img = pfs_image_load_memory(bytes, size, flags);
pfs_image *img = pfs_image_create(w, h, rgba_bytes, flags);
```

Flags: `PFS_IMAGE_REPEAT` (needed for tiling background layers),
`PFS_IMAGE_SMOOTH` (bilinear filtering; the default is crisp).

#### Painting onto images

Paint a filled circle (or a sprite, below) into an image. The change is permanent for the life
of the image (until `pfs_image_free`, or until its pack is freed) and
shows everywhere that image is used:

```c
/* image pixels: centre x, y and radius; colour 0xRRGGBBAA */
pfs_image_paint_circle(img, 40, 25, 6, 0xff000080);    /* half-opaque red */

/* or at a world x/y on a background/effect layer, e.g. under the hero */
pfs_layer_paint_circle(layer, hero->x, hero->y, 10, 0x1a1c2c60);

uint32_t c = pfs_image_pixel(img, 40, 25);              /* read back, 0xRRGGBBAA */
```

* The colour is **32-bit, `0xRRGGBBAA`** (alpha in the low byte, unlike
  the engine's usual `0xRRGGBB`). `AA = 0xff` covers what's there; lower
  alpha blends over it (standard "over" blending, so painting onto a
  transparent area keeps the colour and takes the alpha). `AA = 0` does
  nothing.
* A pixel is painted when its centre is within `radius` of `(x, y)`, so
  edges are hard, pixel-art style. `(0, 0)` is the image's top-left corner.
* Images made with `PFS_IMAGE_REPEAT` wrap: a circle over an edge
  continues on the opposite edge, so tiles stay seamless. Without it,
  the parts outside the image are dropped.
* `pfs_layer_paint_circle` takes the same world coordinates as sprites
  on that plane and paints where that point is drawn **right now**
  (offset, parallax and the current camera are taken into account).
  `pfs_layer_image_point` does just the conversion.
* **Tiled layers repeat the paint.** A repeating layer shows one small
  image many times, so a mark painted on it appears on every copy. For
  marks that belong to one place in the world (scorch marks, footprints,
  splats), put a transparent, world-sized image on its own background
  layer at the same z, created just after the ground (equal z draws in
  creation order), and paint that. The walk demo does this:

  ```c
  uint8_t *clear = calloc((size_t)WORLD_W * WORLD_H, 4);
  decals = pfs_layer_background(0, pfs_image_create(WORLD_W, WORLD_H, clear, 0), 0);
  free(clear);
  ```
* **Stamping sprites.** `pfs_image_paint_sprite(img, sprite, x, y)` paints
  a sprite into an image with its frame's hotspot at image pixel `x, y`;
  `pfs_layer_paint_sprite(layer, sprite)` paints it where the sprite's
  own `x, y` falls on that layer (the sprite can live on any layer). It
  uses the sprite's current frame, `flip_x/flip_y`, `scale` (nearest
  pixel, as drawn), `tint` and `alpha`, with the same blending, wrapping
  and persistence as circles. Not included: the sprite layer's tint/alpha
  and the lighting (a lit target layer is lit anyway). `visible` is
  ignored, so a hidden sprite can serve as a stamp. To stamp fainter
  than the sprite is drawn, change its `alpha` (or `tint`) around the call:

  ```c
  float a = hero->alpha;
  hero->alpha = 0.45f;
  pfs_layer_paint_sprite(decals, hero);   /* a ghost of the hero, left behind */
  hero->alpha = a;
  ```
* **Cost:** the first paint on an image (or the first stamp *from* a
  sprite sheet) reads it back from the GPU once and keeps a CPU copy
  (`w × h × 4` bytes) with the image. Every paint
  after that blends on the CPU and uploads only the rectangle it changed,
  so dozens of small circles per frame are cheap. Painting is fine in
  `init` or `update`.

`pfs_canvas` is a CPU-side RGBA buffer for making images in code
(procedural textures, quick prototypes). It can plot pixels, fill rectangles and draw
**pixel art from strings**:

```c
static const pfs_palette_entry pal[] = { {'k',0x1a1c2c,0}, {'c',0x73eff7,0} };
static const char *gem[] = { "..kk..", ".kcck.", "kcccck", ".kcck.", "..kk.." };
pfs_canvas *c = pfs_canvas_new(64, 64);
pfs_canvas_art(c, 0, 0, gem, 5, pal, 2);    /* '.' and ' ' are transparent */
pfs_image *sheet = pfs_canvas_to_image(c, 0);
pfs_canvas_free(c);
```

### Frames

A **frame** is a rectangle on an image plus a **hotspot** inside that
rectangle:

```c
pfs_frame f = { sheet, /*x,y,w,h*/ 0, 0, 16, 16, /*hot_x,hot_y*/ 8, 15 };
```

When a sprite is drawn, its current frame's hotspot is placed exactly at
the sprite's `(x, y)`. With the hotspot at the feet (as above), `y` *is*
the ground line. That makes depth sorting and placement easy, and lets
frames of different sizes line up. Several frames can share the same
rectangle; for example, a walk cycle stand–left–stand–right uses the stand
cell twice.

### Sprites

```c
pfs_sprite *s = pfs_sprite_new(layer, frames, frame_count);
s->x = 100; s->y = 80;
pfs_sprite_play(s, first_frame, count, fps);   /* looped animation */
```

Fields you can change directly: position, `frame`, `visible`, `flip_x`,
`flip_y`, `alpha`, `tint`, `scale`, `user`.

Sprite-level `width`, `height`, `hot_x`, `hot_y` define the **collision
box**. They default to frame 0's size and hotspot. Override them to
collide with only part of the art, such as the feet of a character or
the trunk of a tree:

```c
player->width = 10; player->height = 5; player->hot_x = 5; player->hot_y = 5;
pfs_rect box = pfs_sprite_box(player);     /* world-space AABB */
if (pfs_sprite_overlap(player, gem)) { ... }
```

### Layers

| Kind | Created with | Space | Lit | Contents |
|---|---|---|---|---|
| Background | `pfs_layer_background(z, img, flags)` | world | yes | one image, offset, parallax, repeat X/Y |
| Sprites | `pfs_layer_sprites(z, flags)` | world | yes | sprites; `PFS_SORT_Y` for top-down depth |
| Effect | `pfs_layer_effect(z, img, flags)` | world | no | like background, drawn over the lit scene |
| UI | `pfs_layer_ui(z)` | screen | no | sprites positioned in screen pixels |

Every layer has `visible`, `alpha` (whole-layer opacity), `tint` and `z`.
Per-pixel alpha in images always blends.

**Draw order:** all background + sprite layers, sorted by `z` (equal z
keeps creation order); then effect layers by `z`; then UI layers by `z`.
A background with a higher `z` than a sprite layer is drawn over it,
which is how you make foreground scenery.

**Offset and scroll multiplier (background/effect layers).** `offset_x/y`
is where the image's top-left sits. `scroll_x/y` is the **scroll
multiplier**: how fast the layer scrolls compared with the camera,
per axis. Both default to `1`.

* `1.0` – normal speed: the layer moves with the world;
* `2.0` – double speed: feels nearer than the scene (foreground fog,
  cloud shadows);
* `0.5` – half speed: feels further away (distant hills, sky);
* `0.0` – doesn't scroll: fixed to the screen;
* negative values scroll the opposite way.

Stacking layers with different multipliers gives classic parallax:

```c
pfs_layer *sky   = pfs_layer_background(0, sky_img,   PFS_REPEAT_X);
pfs_layer *hills = pfs_layer_background(1, hills_img, PFS_REPEAT_X);
pfs_layer *fog   = pfs_layer_effect(0, fog_img, PFS_REPEAT_X | PFS_REPEAT_Y);
sky->scroll_x   = 0.25f;  sky->scroll_y = 0;   /* barely moves */
hills->scroll_x = 0.5f;   hills->scroll_y = 0;
fog->scroll_x   = 2.0f;   fog->scroll_y = 2.0f; /* rushes past */
```

The maths: a layer pixel at `L` appears at world position
`L + offset + camera_top_left × (1 − scroll)`. So when the camera moves
by Δ, the layer moves on screen by `Δ × scroll`. The multiplier is
independent of zoom.

With `PFS_REPEAT_X/Y` the image tiles endlessly in that direction, which
needs an image made with `PFS_IMAGE_REPEAT`. Animate `offset_x/y` to make
it drift. A background or effect layer's image can be swapped at any time
with `layer->image = other;` (it takes effect the next frame; use an
image with `PFS_IMAGE_REPEAT` if the layer repeats). **`PFS_SORT_Y`** on a sprite layer draws sprites in order of
their `y` so that things lower on the screen overlap things above them.

### UI images

A whole image on a UI layer, placed by its top-left corner. There's no
hotspot and no frame set to manage:

```c
pfs_sprite *box = pfs_ui_image(ui, pfs_pack_image(pack, "panel"), 232, 4);
box->x = 10;                                   /* move it any time */
pfs_ui_image_set(box, pfs_pack_image(pack, "panel_red"));   /* swap the image */
pfs_sprite_free(box);                          /* remove it */
```

It returns an ordinary sprite, so `visible`, `alpha`, `tint` and `scale`
work as usual. UI coordinates are virtual-screen pixels (320×240 by
default), origin top-left. It also works on a world sprite layer. Free
the sprite before its image.

### Image fonts

A font is a table of characters cut from images. Each entry gives the
character (case sensitive), the image it's on, the top-left x, y of the
character there, and its width. The height is set once for the whole font,
along with the font index (`0` to `PFS_MAX_FONTS - 1`, i.e. 0–15):

```c
pfs_image *sheet = pfs_pack_image(pack, "font");
pfs_glyph glyphs[] = {
    /* ch   image  x   y   w */
    { 'A', sheet,  0,  0,  8 },
    { 'B', sheet,  8,  0,  8 },
    { 'i', sheet, 16,  0,  4 },
    { ' ', sheet, 20,  0,  6 },    /* a space: any empty area, with a width */
};
pfs_font_define(0, 11, glyphs, 4);     /* font 0, characters 11 pixels high */
```

* The **width is also how far the pen moves** to the next character, so
  include any gap between letters in it.
* Characters the font doesn't define are **skipped**: not drawn and they
  take no space. Define `' '` to get spaces.
* A font can use several images. It refers to them rather than copying
  them, so painting an image changes its characters too. Freeing an image
  removes its characters from every font.
* Calling `pfs_font_define` again for the same index replaces the font;
  `pfs_font_define(i, 0, NULL, 0)` (any `count` of 0) clears it.
* Entries with no image, a width ≤ 0, or a rectangle that runs off their
  image are skipped with a warning. It returns how many characters it
  defined, or -1 for a bad index or height.

Writing text, top-left of the first character at x, y:

```c
/* in update, every frame the text should show */
pfs_font_write(ui, 0, 8, 8, "SCORE");
pfs_font_writef(ui, 0, 8, 20, "GEMS %d/%d", got, total);
int w = pfs_font_width(0, "PAUSED");                   /* measure without drawing */
pfs_font_write(NULL, 0, (320 - w) / 2, 100, "PAUSED"); /* centred, above all UI */
```

* **Line breaks:** `'\n'`, `'\r'` or `"\r\n"` start the next line at
  `x, y + line × height`, where `line` counts from 0.
* **Per frame:** text is drawn for the current frame only, like debug
  text, so call it from `update` each frame. That suits text that
  changes (scores, timers) and means there's nothing to remove.
* **Layering:** it's drawn on the given UI layer after that layer's
  sprites, so it sits on top of panels made with `pfs_ui_image`. It takes
  the layer's visibility, tint and alpha (so a layer's tint colours its
  text) and UI brightness. Pass `NULL` to draw on top of every UI layer.
* All three return or measure the **width of the widest line** in pixels.
  For the height, multiply the number of lines by `pfs_font_height(font)`.

The walk demo defines a font from `font.png` (a chunky 3×5 pixel font
drawn at 2× with a shadow) and shows `GEMS n/12` on a `pfs_ui_image`
panel at the top right, plus a centred two-line message when every gem
is found.

### Camera

```c
pfs_camera *cam = pfs_camera_get();
cam->x = player->x; cam->y = player->y;   /* world point at screen centre */
cam->zoom = 2.0f;                         /* 2x magnification */
cam->bounds_w = WORLD_W; cam->bounds_h = WORLD_H;   /* optional clamp */
```

The camera position is snapped to the pixel grid at the current zoom so
pixel art doesn't shimmer while scrolling.

#### Camera in 3D: position, pitch, yaw, roll

The camera sits at `(x, y, z)`. With `pitch = yaw = roll = 0` (the
default) it looks straight down the z axis and `(x, y)` is the world
point at the screen centre. The default `z` is `PFS_CAMERA_Z` (1024). A
layer lies on the world plane `z = layer->z * PFS_LAYER_DEPTH` (16 units
per step, higher = nearer).

It has two projection modes, set with `cam->projection` or flipped with
`pfs_camera_toggle_projection()` (returns the new mode):

* **`PFS_ORTHOGRAPHIC`** (default): no perspective, the flat 2D look.
  `z` changes nothing on screen. It only matters once the camera turns:
  it's the pivot for pitch and yaw, and where `pfs_camera_look_at()`
  looks from.
* **`PFS_PERSPECTIVE`**: nearer things look bigger. `z` is now a real
  distance, so moving the camera closer makes everything bigger, and a
  tilted view shrinks towards the horizon. The default field of view
  (`cam->fov = 0`, about 13°) is chosen so that from the default height
  the z = 0 plane looks exactly as it does orthographically. Switching
  mode in a straight-on view therefore barely changes the picture, except
  that higher layers (clouds, say) look slightly bigger and scroll
  slightly faster: free parallax. Set `cam->fov` (vertical, in radians)
  for a wider or narrower lens. `zoom` still works; in perspective it
  narrows the lens rather than moving the camera. Anything at or behind
  the camera isn't drawn.

| Field | Rotation | Positive means |
|---|---|---|
| `yaw` | about the vertical (y) axis | view turns towards +x (right) |
| `pitch` | about the horizontal (x) axis | view tilts towards −y (up the screen) |
| `roll` | about the view axis | picture rotates clockwise |

Angles are in radians. The three helpers:

```c
/* Turn the camera (pitch + yaw) to look at a world point from where it
 * is; the point then sits at the screen centre. Position, zoom and roll
 * stay as they are. Returns -1 if the point is the camera's position. */
pfs_camera_look_at(hero->x, hero->y, layer->z * PFS_LAYER_DEPTH);

/* Back to straight-on: pitch = yaw = roll = 0, z = PFS_CAMERA_Z.
 * x, y, zoom, projection, fov and bounds are kept. */
pfs_camera_reset_view();

/* Orthographic <-> perspective. */
pfs_camera_toggle_projection();

/* Where a world point lands on the virtual screen (pixels from the
 * top-left), e.g. to put a UI marker over a sprite. Returns -1 if the
 * point is behind a perspective camera (not on screen). */
float sx, sy;
if (pfs_camera_project(hero->x, hero->y, layer->z * PFS_LAYER_DEPTH, &sx, &sy) == 0)
    marker->x = sx, marker->y = sy;
```

For example, to swing the camera around a sprite, move the camera on an
arc around it and look at it every frame. This is what the walk demo's
**C** key does (**P** toggles perspective):

```c
float a = 0.7f * sinf(t);                  /* swing ±40° */
cam->x = hero->x + 800 * sinf(a);
cam->y = hero->y + 700;                    /* below the hero = looking up the map */
cam->z = 800 * cosf(a) + plane_z;          /* ~1100 away: about 1:1 in perspective */
pfs_camera_look_at(hero->x, hero->y, plane_z);
```

Things to know:

* Camera **bounds** clamp `x`/`y`, which assumes the straight-on view.
  Set `bounds_w = 0` while moving the camera around in 3D.
* Layers are flat planes, so tilted views show sprites foreshortened
  along with the ground (they're not turned to face the camera).
* **Seen from behind.** Layers face +z, towards the default camera. When
  the camera looks at a plane from its back, sprites on it show their
  front image **mirrored** (the same quad seen from the other side, so it
  costs nothing extra). They're drawn in the reverse order, so whatever
  was in front from the front is behind from the back. **Background and
  effect layers seen from behind are not drawn**, so they don't hide the
  sprites; you see the clear colour instead. This is decided from the
  geometry, not from fixed yaw angles. In orthographic, the view
  direction decides: it applies past 90° of yaw from straight-on, past
  90° of pitch, or any mix, from whatever orientation you started. In
  perspective, each plane is judged separately: a plane is seen from
  behind when the camera's `z` is below it. So a camera at `z = -1024`
  looking up at the scene sees every sprite's back, while one between two
  planes sees the lower one's front and the upper one's back.
* Background and effect layers are drawn over the whole area of their
  plane the screen covers, however the camera is turned. Parallax
  (`scroll_x/y`) is measured from the point seen at the screen centre.

### The observer (easter egg)

One static image floats `PFS_OBSERVER_DISTANCE` (1024) world units behind
the camera, on the plane `z = camera z + 1024`. That's further along +z,
the side the camera normally looks from. In normal play it's behind the
camera and never drawn. It only appears when the camera looks at the
scene from behind (see *Seen from behind* above): spin round the hero and
there it is, watching.

```c
/* init: image and hotspot (in image pixels) */
pfs_observer *obs = pfs_observer_set(pfs_pack_image(pack, "observer"), 20, 39);

/* update: position it like a sprite (world x, y of its hotspot) */
obs->x = hero->x;
obs->y = hero->y - 24;

obs->image = pfs_pack_image(pack, "observer_2");   /* swap the image any time */
obs->visible = 0;                                  /* or hide it */
```

* The whole image is shown: no frames or animation. Swap `image` to
  change it.
* It's drawn behind the sprites (in its plane's depth order) and unlit.
  Scene brightness still applies, so it fades with everything else.
* It's the right way round when you've spun round by **yaw** (the image is
  pre-mirrored because it's seen from behind). After a 180° pitch instead,
  it shows upside-down like everything else.
* Because its plane is far from the sprites' planes, it shifts across the
  screen as the camera turns, like any distant object. It's centred
  behind its x, y when the camera faces straight back (180°).
* Freeing its image clears `obs->image`, so a stale image is never drawn.

The walk demo's **V** key spins the camera all the way round the hero,
and the observer appears around 180°.

### Lighting

```c
pfs_set_ambient(0x5468b0, 0.35f);                     /* moonlit night */
pfs_light *l = pfs_light_add(x, y, 0xffc070, 1.1f, 96); /* colour, intensity, radius */
l->x = player->x;      /* move it every frame */
l->enabled = 0;        /* or switch it off */
```

Lights are omni-directional and always shine straight down onto the
scene. For each pixel of a lit layer:

```
light  = ambient + Σ colour × intensity × (1 − distance/radius)²
output = texel × light
```

The default ambient is white at level 1, so a scene with no lights set
looks unlit. Up to `PFS_MAX_LIGHTS` (32) at a time. Effect layers, UI and
debug text ignore lighting.

---

## 5. The render pipeline (per frame)

All drawing goes through one batched quad renderer (`quad()` in
`pfs_render.c`) and one shader. Quads are queued and sent to the GPU in
one draw call until the texture or transform changes. Keeping sprite
frames together on sheets keeps the number of draw calls low.

1. **Virtual screen** – bind the off-screen framebuffer (virtual
   resolution), clear to `clear_color` × scene brightness.
2. **World pass (lit)** – planes seen from behind are drawn in reverse
   order, sprite layers only (see §4 Camera). Camera matrix = projection (orthographic or
   perspective, with zoom) × roll × pitch × yaw × translate(−camera
   position) (`camera_matrix()` in `pfs_camera.c`). Draw background and sprite layers in
   z order. Lighting is applied per pixel in this pass ("apply lighting"
   in the brief), then scene brightness.
3. **Effect layers** – same camera, lighting off, scene brightness.
4. **UI layers** – screen-space projection, lighting off, UI brightness.
5. **Present** – draw the virtual screen onto the window at the largest
   whole-number scale that fits, centred (letterboxed), offset by any
   screen shake. Then the flash overlay, then debug text at native window
   resolution.
6. **Screenshot** (if requested) and **swap**.

Each layer also has a 3D depth (`z × 16` world units). With the camera
facing straight on, that changes nothing visually, but once the camera is
turned (pitch/yaw) the planes separate, giving the 2.5D look.

---

## 6. Screen effects

```c
pfs_fx_flash(0xffffff, 0.8f, 0.3f);   /* colour, peak opacity, seconds (fades out) */
pfs_fx_shake(4.0f, 0.4f);             /* amplitude in virtual pixels, seconds (decays) */
```

Both are applied in the present pass, so they affect the whole composed
image, UI included.

### Brightness (fades)

There are two brightness levels. Every colour drawn in their part of the
picture is multiplied by them:

| Level | Covers |
|---|---|
| scene | background, sprite and effect layers, and the clear colour |
| UI | UI layers |

```c
pfs_set_brightness(0.5f);          /* both at once */
pfs_set_scene_brightness(0.0f);    /* just the scene (e.g. pause screen over black) */
pfs_set_ui_brightness(1.0f);       /* just the UI */
float b = pfs_scene_brightness();  /* and pfs_ui_brightness() */
```

1 is normal (the default), 0 is black. Values above 1 brighten, and
bright colours clip to white. Negative values count as 0. The level is
just a number; the game animates it. A fade to black over half a second,
in `update()`:

```c
fade -= dt / 0.5f;
if (fade < 0) fade = 0;
pfs_set_brightness(fade);
```

The walk demo's **B** key fades to black and back this way. Brightness
is applied in the shader, per pass, after lighting. Flash, shake and
debug text are drawn afterwards and aren't affected, so a flash still
shows over a black screen.

---

## 7. Input

Virtual console buttons map the keyboard and the first connected gamepad
(hot-plug supported) onto one set of buttons:

| Button | Keyboard | Gamepad |
|---|---|---|
| `PFS_BTN_UP/DOWN/LEFT/RIGHT` | arrows, WASD | d-pad, left stick |
| `PFS_BTN_A` / `B` / `X` / `Y` | Z or J / X or K / L / I | face buttons by position: bottom / right / left / top |
| `PFS_BTN_L` / `R` | none | shoulders (LB / RB) |
| `PFS_BTN_L2` / `R2` | none | triggers, pressed past half way |
| `PFS_BTN_L3` / `R3` | none | stick clicks |
| `PFS_BTN_START` | Enter | Start |
| `PFS_BTN_SELECT` | Tab | Back |

`pfs_button_down()` is true while a button is held; `pfs_button_pressed()`
is true only on the frame it goes down. For other keys use
`pfs_key_down/pressed(PFS_KEY_*)`. Key codes are USB-HID scancodes, so
they refer to physical positions and are the same on every keyboard
layout. C and V are deliberately not mapped to X and Y, since games
often use them for their own keys.

### Analog sticks and triggers

```c
float sx = pfs_pad_axis(PFS_AXIS_LEFT_X);    /* -1..1, +x right */
float sy = pfs_pad_axis(PFS_AXIS_LEFT_Y);    /* -1..1, +y down  */
float rt = pfs_pad_axis(PFS_AXIS_R2);        /* 0..1            */
```

* **Range:** sticks read −1 to 1 and triggers 0 to 1. Every axis reads 0
  with no gamepad, since the keyboard has no analog input.
* **When values update:** they're read once per frame, in the input step
  before `update`.
* **Dead zone:** the sticks have a round dead zone, default 0.2, set with
  `pfs_pad_set_deadzone`. Inside it a stick reads exactly 0. Past it, the
  length is rescaled from the dead zone up to full tilt onto 0 to 1,
  keeping the direction, so movement starts smoothly. The length is
  capped at 1, so diagonals aren't faster.
* **Left stick as d-pad:** the left stick still drives the d-pad buttons
  (past about 37% tilt), for games that only want digital directions.
* **Triggers as buttons:** a trigger counts as pressed (`PFS_BTN_L2/R2`)
  at half way.

`pfs_pad_connected()` and `pfs_pad_name()` say whether a gamepad is in use
and what SDL calls it. The engine uses the first gamepad found. When it's
unplugged, the engine switches to the next one, if any. When no gamepad is
left, every pad button and axis reads 0.

---

## 8. Platform layer and OpenGL loading

Only two files include SDL. `src/pfs_platform_sdl.c` implements a
handful of `plat_*` functions (window/context, poll, swap, drawable size,
clock, sleep, file reading, base path), and `src/pfs_audio_sdl.c` owns
the audio device and music player. Porting to another backend means
reimplementing those two files. Target platforms are Linux, Windows and
macOS, all through SDL2.

The engine has its own minimal OpenGL loader (`src/pfs_gl.h`). It declares
only the GL types, constants and functions we use and resolves them at
runtime through `SDL_GL_GetProcAddress`. That means no dependency on
platform GL headers or GL link libraries, and the same code builds on
Linux, Windows and macOS. To use a new GL function, add one line to the
`PFS_GL_FUNCS` list and a matching `#define`.

The engine requests an **OpenGL 3.3 core** context (forward-compatible on
macOS), which runs on virtually any GPU from the last 15 years.

---

## 9. Debug text

```c
pfs_debug_text(8, 8, 0xffffff, 0, "FPS %.0f", pfs_fps());   /* scale 0 = auto */
```

It's drawn every frame you call it, in window pixels, with a drop shadow.
The font is DejaVu Sans Mono rendered into an embedded 8×16 bitmap
(`src/pfs_debug_font.h`), so it works on any system with no font library
or font files. Regenerate it with `python3 tools/gen_debug_font.py
[font.ttf]` (needs Pillow). For text in the game itself, use image fonts
(§4, "Image fonts"), which draw in the virtual screen like everything
else.

---

## 10. Asset packs

A game ships its assets as one `.pfs` file built by `tools/pfs_pack` from
a text manifest. [ASSETS.md](ASSETS.md) covers the manifest syntax,
workflow and file format. In code:

```c
char path[1024];
snprintf(path, sizeof path, "%sgame.pfs", pfs_base_path());  /* next to the exe */
pfs_pack *pack = pfs_pack_load(path);

pfs_image *ground = pfs_pack_image(pack, "ground");
int n;
const pfs_frame *walk = pfs_pack_frames(pack, "hero_down", &n);
pfs_sprite *hero = pfs_sprite_new(layer, walk, n);
pfs_music *theme = pfs_pack_music(pack, "theme");
```

Everything returned belongs to the pack and stays valid until
`pfs_pack_free(pack)`. Packs still loaded at exit are freed
automatically. To change a sprite's animation, point `sprite->frames` at
another frame set (the demo swaps walk cycles this way when the player
turns).

To ship without a pack file, compile the pack into the game instead
(`pfs_pack <manifest> game_pack.c`, or `pfs_add_embedded_pack` in CMake)
and load it with `pfs_pack_load_memory(game_pack, game_pack_size)`.
Everything else is the same. See ASSETS.md, "Compiling the pack into the
game".

---

## 11. Music

One track plays at a time, at normal speed, looped or once.

```c
pfs_music *theme = pfs_pack_music(pack, "theme");   /* or pfs_music_load("x.ogg") */
pfs_music_play(theme, 1);          /* 1 = loop; replaces whatever was playing */
pfs_music_stop();
pfs_music_set_volume(0.7f);        /* 0..1 */

pfs_music_playing();               /* 1 while a track plays (0 after a one-shot ends) */
pfs_music_position();              /* seconds into the track (wraps when looping) */
pfs_music_position_samples();      /* sample frames, at the track's own rate */
pfs_music_seek(32.0);              /* jump there and play on (or _seek_samples) */
pfs_music_sample_rate(NULL);       /* e.g. 44100 (NULL = current track) */
pfs_music_length(NULL);            /* track length in seconds */
pfs_music_level();                 /* 0..1 peak of the track's own waveform */
```

**Formats:** OGG Vorbis (recommended; streamed and decoded on the fly by
`stb_vorbis`, so a long track uses little memory) and WAV (PCM; decoded
once by SDL). Any sample rate and mono or stereo work.

**How it plays:** the audio device runs at 48 kHz stereo float. SDL's
mixer callback runs on its own thread and pulls from the current track
through an `SDL_AudioStream`, which converts the track's rate, channel
count and sample format to the device's. That's how every track plays at
its correct speed and pitch. Then comes the level meter, then volume. All
public calls lock the device briefly while they change player state.

**Position** counts the audio actually handed to the sound device, so it
follows what you hear (within one device buffer, about 20 ms) rather than
how far the decoder has read ahead. `pfs_music_position_samples()` is the
same position in the track's own sample frames.

**Seeking** (`pfs_music_seek`, `pfs_music_seek_samples`) moves the
decoder and clears the conversion stream, so nothing queued for the old
point is played. The new point is heard from the next mix block, the
same delay as starting a track, and the position reports it at once.
An OGG seek takes well under a millisecond: stb_vorbis searches the
file in memory and decodes from the nearest page. A WAV seek just moves
a read offset. Looping tracks wrap a seek past the end; others end.

**Level** is the peak amplitude of the track's waveform over the most
recent mix block, measured *before* volume is applied. It describes the
sound itself, not how loud you've set it. The demo makes the lantern
flicker with it. (Sound effects have a proper trigger flag, §12.)

If no audio device can be opened, the engine prints a warning and keeps
running silently.

---

## 12. Sound effects

Sound effects are short samples, WAV or OGG, listed in the manifest with
`sound <name> <file>` and packed as usual. Every sound is decoded into
memory when the pack loads, so playing one costs nothing. They play at
normal speed, mixed on top of the music.

```c
pfs_sound *boom = pfs_pack_sound(pack, "boom");  /* by name, or ...        */
pfs_sound *s0   = pfs_pack_sound_at(pack, 0);    /* by number, in manifest
                                                    order (pfs_pack_sound_count) */
pfs_sound_play(boom, 0);           /* start an instance; 1 = loop the whole sample */
pfs_sound_stop(boom);              /* stop every instance of it */
pfs_sound_stop_all();
pfs_sound_set_volume(boom, 0.9f);  /* 0..1 (default 1), takes effect at once */
pfs_sound_playing(boom);           /* how many instances are playing */
pfs_sound_length(boom);            /* seconds; also _sample_rate, _channels */
```

Each play starts a new **instance**, so a sound can overlap itself (rapid
gunfire, say). Volume, stop and the trigger belong to the sound and act
on all of its instances. Up to `PFS_SOUND_VOICES` (32) instances play at
once. Past that, starting another cuts off the oldest one-shot (or the
oldest loop if every instance is looping). Outside packs,
`pfs_sound_load("x.wav")` and `pfs_sound_load_memory()` work too.

### Trigger flag

A sound can raise a flag when it gets loud. Game logic checks the flag
and decides what to do with it: no callbacks.

```c
pfs_sound_set_trigger(boom, 0.8f);          /* 0 or lower = off (the default) */
...
/* in update(): */
if (pfs_sound_triggered(boom)) pfs_fx_shake(4, 0.4f);
```

The rule: if **any** sample value of the sound played since the previous
frame, multiplied by the sound's volume, reaches the trigger level, the
flag is set for this frame. The test is `|value| × volume ≥ level`, with
values scaled so full scale is 1 (a 16-bit value is divided by 32768).
At the start of the next frame the flag is worked out afresh. With a
trigger of 0.8 and a volume of 0.9, a 16-bit sample needs a value of at
least 29128 or at most −29128 (0.8 / 0.9 × 32768 = 29127.1).
Any channel of a stereo sample counts. Several instances of one sound
share its flag.

The check uses the file's own sample values (decoded from OGG), before
resampling to the device rate and before mixing. Resampling can't add or
remove a trigger. `pfs_sound_level(s)` gives this frame's peak × volume
(0..1) if you'd rather compare it yourself.

Timing: the flag is worked out from what the mixer produced since the last
frame. Audio is mixed a little ahead of being heard (one device buffer,
about 20 ms, plus the system's own latency), so the flag can arrive a
frame or two before the sound reaches the speakers. In the walk demo,
**Space** plays `boom`, and its flag (trigger 0.7) shakes the screen. It also paints a scorch mark under the hero into a world-sized decal layer, and **T** stamps a faded copy of the hero there (see "Painting onto images", §4).

### How it's mixed

At load, each sound is decoded to float and converted once to the device
format (48 kHz stereo) with `SDL_AudioStream`. A "peak map" is built
alongside it: for each output frame, the loudest original sample that maps
to it. The mixer adds every instance's converted samples × volume to the
music, then clamps. While doing so it records each sound's highest
peak-map value × volume. At the start of every frame (just before
`update()`), `audio_tick()` turns that into the flag and resets it.

---

### Master volume

```c
pfs_set_master_volume(0.5f);   /* 0..1, default 1: everything you hear */
float v = pfs_master_volume();
```

The master volume scales the final mix (music and all sounds) and is
meant for the player's volume setting. It's applied **last**, after
every level and trigger has been measured. It never affects
`pfs_sound_triggered()`, `pfs_sound_level()` or `pfs_music_level()`: a
sound triggers on exactly the same frames at master 0 as at master 1, so
gameplay doesn't change with the player's volume. (Each sound's own
volume does count towards its trigger, as described above.) The test
suite checks this: the same sounds give identical flags and levels at
both settings.

The full mix is:

```
out = clamp((music x music volume + sum(sound x its volume)) x master)
```

---

## 13. Not built yet

See `DEVELOPMENT_NOTES.md` → *Roadmap* for the current list.
