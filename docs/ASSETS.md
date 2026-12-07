# Assets and the packer

A game's images, sprite frames, music and sounds are listed in a
**manifest** (plain text) and compiled by **`pfs_pack`** into a single
`.pfs` **asset pack**. The game loads that one file at start-up (see
ENGINE.md §10).

```
assets/*.png, *.ogg, *.wav  ─┐
assets/game.manifest  ───────┴─>  pfs_pack  ─>  bin/game.pfs  ─>  pfs_pack_load()
```

---

## 1. Running the packer

```bash
./bin/pfs_pack assets/game.manifest bin/game.pfs   # build
./bin/pfs_pack assets/game.manifest game_pack.c    # build as C source
./bin/pfs_pack --list bin/game.pfs                 # inspect
```

`--list` shows every entry with its type, size and details (image size,
frame count, audio rate, channels and length).

The packer checks every input and stops with `file:line: message` on the
first problem. It catches unreadable files, images that don't decode,
frames outside their image, audio that isn't valid OGG Vorbis or PCM
WAV, duplicate names, and unknown directives. A manifest with no
entries isn't an error: it makes an empty pack (with a note), so a new
game builds before it has any assets.

### With CMake

`CMakeLists.txt` provides a helper that rebuilds a pack whenever its
manifest, its assets or the packer change:

```cmake
pfs_add_pack(<target> <manifest> <output.pfs> <asset files...>)
add_dependencies(my_game <target>)
```

The walk demo uses it to produce `bin/walk.pfs` on every build.

### Compiling the pack into the game

To ship a single executable with no `.pfs` file, give the packer an
output name ending in `.c`. It builds exactly the same pack, then writes
it as C source: `game_pack.c` holds the bytes as an array and
`game_pack.h` declares them:

```c
extern const unsigned char game_pack[];
extern const size_t game_pack_size;
```

The array is named after the file; `--symbol <name>` picks another name.
The game loads it with `pfs_pack_load_memory` instead of `pfs_pack_load`
and everything else is the same:

```c
#include "game_pack.h"
pfs_pack *pack = pfs_pack_load_memory(game_pack, game_pack_size);
```

In CMake:

```cmake
pfs_add_embedded_pack(<target> <manifest> <output.c> <asset files...>)
target_link_libraries(my_game PRIVATE <target>)
```

This makes a static library from the generated file, adds its folder to
the include path and rebuilds it whenever an asset changes. Put the
output in the build tree (e.g. `${CMAKE_BINARY_DIR}/embedded/game_pack.c`):
it's generated, so don't commit it. `test_engine_embedded` uses this to
run the pack checks on a compiled-in copy of the walk pack.

Notes:

* **Size and build time.** The executable grows by the size of the pack.
  The `.c` file is about 3.6 times the pack size. GCC compiles a 20 MB
  pack in about 3 seconds. MSVC is slower, but it only recompiles when
  the assets change.
* **Memory.** The pack lives in the executable's read-only data, so
  nothing is copied at load. Music streams from it as usual.
* **Antivirus.** The bytes are the same as in the `.pfs` file: PNG, OGG
  and WAV data, which stay compressed. Embedded assets are common in
  games and aren't a problem in themselves. False alarms are mostly about
  unsigned executables from unknown publishers; the fix for that is code
  signing, not changing the data. Don't put executables or scripts in a
  pack with `data`, because that is the kind of content scanners look
  for.

---

## 2. Manifest syntax

One directive per line. `#` starts a comment, fields are separated by
spaces or tabs, and file paths are relative to the manifest (absolute
paths also work). Names are up to 39 characters and must be unique
within their type: an image and a frame set may share a name.

| Directive | Meaning |
|---|---|
| `image <name> <file> [repeat] [smooth]` | PNG, BMP or TGA image. `repeat` is required for tiling background/effect layers; `smooth` enables bilinear filtering (default is crisp pixels). |
| `frame <set> <image> <x> <y> <w> <h> <hot_x> <hot_y>` | Append one frame to frame set `<set>`: a rectangle on `<image>` plus its hotspot. |
| `grid <set> <image> <cw> <ch> <hot_x> <hot_y> <col,row>...` | Append frames cut from a grid of `cw`×`ch` cells, in the order listed. Each frame gets the same hotspot. |
| `music <name> <file>` | OGG Vorbis (recommended) or WAV music track. |
| `sound <name> <file>` | WAV or OGG sound effect, decoded when the pack loads. Sounds are also numbered 0, 1, 2… in the order they're listed (`pfs_pack_sound_at`). |
| `data <name> <file>` | Any file, stored verbatim (`pfs_pack_data()`). |

`frame` and `grid` both *append*, so a set can be built over several
lines. A set can even mix images. Cells can repeat, which is how a walk
cycle reuses its standing pose:

```text
image  sheet   sheet.png
image  ground  ground.png  repeat

#      set        image  cell   hot   cells: stand, step L, stand, step R
grid   hero_down  sheet  16 16  8 15  0,0 1,0 0,0 2,0

frame  tree       sheet  64 0  16 19  8 18
music  theme      theme.ogg
```

In code, `pfs_pack_frames(pack, "hero_down", &n)` returns those 4
frames, ready for `pfs_sprite_new(layer, frames, n)`.

### Choosing hotspots

The hotspot is the point of the frame placed at the sprite's `(x, y)`.
For top-down and side-on games, put it at the **feet** (bottom centre).
Then `y` is the ground line, y-sorting works naturally, and frames of
different heights stay planted.

---

## 3. Audio guidelines

* **Music:** OGG Vorbis. It's streamed from the pack, so length barely
  affects memory. Any sample rate works (it's converted at playback);
  44.1 or 48 kHz is typical. For seamless loops, make the file an exact
  whole number of bars with no padding at the end.
* **Sounds:** short WAVs (PCM 8/16/32-bit or float) or OGG. They're held
  decoded in memory (48 kHz stereo float, about 384 KB per second), so
  keep them short. The trigger flag measures the file's own sample values,
  so normalise sounds you'll use for triggers to a known peak.
* The packer rejects compressed WAV variants (ADPCM etc.); convert them
  to PCM or OGG.

To make an OGG from a WAV: `oggenc -q 4 -o out.ogg in.wav` (from
`vorbis-tools`).

---

## 4. The demo's assets

`demos/walk/assets/` holds the committed source assets plus the scripts
that produced them:

* `make_art.py` writes `sheet.png`, `ground.png`, `clouds.png`,
  `observer.png` (the easter egg, see ENGINE.md), `font.png` (the demo's
  image font: glyphs in a 12×11 grid in the order of `FONT_ORDER`; its
  glyph widths must match `FONT_ART_W` in `main.c`, which the script
  prints) and `panel.png` (the UI box behind the gem count)
  (pixel art from strings, plus procedural ground and cloud shadows).
  Needs Pillow.
* `make_music.py` synthesises `theme.ogg`, an original 17-second
  chiptune loop. It needs `oggenc`.
* `make_sounds.py` synthesises `chime.wav` (gem pickup) and `boom.ogg`
  (explosion, peak 0.95, used for the trigger-flag demo). It needs
  `oggenc`.
* `walk.manifest` lists them all.

You only need the scripts to change the art or music. Normal builds just
pack the committed files.

---

## 5. File format (version 1)

Defined in `src/pfs_pack_format.h`, which the engine and the packer
share. Little-endian throughout.

```
Header     16 bytes   "PFSPACK1" | u32 version (1) | u32 entry_count
Directory  64 bytes per entry:
           char name[40] (NUL-terminated) | u32 type | u32 flags
           | u64 offset | u64 size
Data       one blob per entry, each starting on a 16-byte boundary
```

| Type | Value | Blob |
|---|---|---|
| IMAGE | 1 | The original PNG/BMP/TGA bytes. Flags: bit 0 repeat, bit 1 smooth. |
| FRAMES | 2 | `u32 count`, then `count` × 28-byte records: `u32 image` (directory index), `i32 x, y, w, h, hot_x, hot_y`. |
| MUSIC | 3 | The original OGG or WAV bytes. Played in place, not copied. |
| SOUND | 4 | The original WAV or OGG bytes, decoded at load. |
| DATA | 5 | The file, verbatim. |

Images are stored as compressed PNGs and decoded once at load time, which
keeps packs small. Loading reads the whole pack into memory, uploads every
image to the GPU and resolves frame sets. Music then streams straight
from that memory.

When the format changes, bump `PFS_PACK_VERSION`; the loader rejects
versions it doesn't know.
