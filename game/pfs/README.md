# pfs

The game, built on the pfs_gl engine (the repository root, `../..`).

```
game/pfs/
├── CMakeLists.txt   builds the game (Debug or Release) and its assets
├── main.c, main.h   the game's code
├── pfs.manifest     the list of assets to pack
├── assets/          the asset files (PNG, OGG, WAV, ...)
├── bin/debug/       the Debug build ends up here    (not committed)
├── bin/release/     the Release build ends up here  (not committed)
└── build/           CMake's working folders         (not committed)
```

Commands below are run from the **repository root**.

---

## 1. What you need

| | Install |
|---|---|
| **Linux** | `sudo apt install build-essential cmake libsdl2-dev` |
| **macOS** | `xcode-select --install`, then [Homebrew](https://brew.sh) and `brew install cmake sdl2` |
| **Windows** | Visual Studio 2022 with **"Desktop development with C++"** (includes CMake), and the SDL2 development package `SDL2-devel-2.32.10-VC.zip` from github.com/libsdl-org/SDL/releases, unzipped somewhere, e.g. `C:\libs\SDL2-2.32.10` |

OpenGL 3.3 is needed to run the game (any GPU driver from the last decade).
Nothing else: image and audio decoding are built into the engine.

---

## 2. Debug and Release builds

| | Debug | Release |
|---|---|---|
| Optimisation | none | full (`-O3`, MSVC `/O2`) plus link-time optimisation |
| Debug info | full, for stepping through in a debugger | none (stripped on Linux) |
| `assert()` | on | off |
| `GAME_DEBUG` defined | yes | no |
| Console window on Windows | kept (engine messages show there) | removed |
| Output | `game/pfs/bin/debug/` | `game/pfs/bin/release/` |

The engine is compiled the same way as the game. Wrap debug-only code
(readouts, cheat keys, extra logging) in `#ifdef GAME_DEBUG` and it
disappears from the Release build.

Only `Debug` and `Release` exist; anything else stops with an error.
Leaving the type out gives a Debug build.

### Linux and macOS

One build folder per type. Configure once, then build as often as you
like.

Debug:

```bash
cmake -S game/pfs -B game/pfs/build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build game/pfs/build/debug -j
./game/pfs/bin/debug/pfs
```

Release:

```bash
cmake -S game/pfs -B game/pfs/build/release -DCMAKE_BUILD_TYPE=Release
cmake --build game/pfs/build/release -j
./game/pfs/bin/release/pfs
```

On macOS, double-clicking the executable in Finder opens a Terminal
window alongside it, even for Release; run it from a terminal, or wait
for `.app` packaging (on the engine roadmap).

### Windows (Visual Studio)

One build folder; choose the type when building. Use the
**"x64 Native Tools Command Prompt for VS 2022"**.

Configure once (point `SDL2_DIR` at the `cmake` folder of the SDL2
package):

```bash
cmake -S game/pfs -B game/pfs/build -A x64 -DSDL2_DIR=C:\libs\SDL2-2.32.10\cmake
```

Then:

```bash
cmake --build game/pfs/build --config Debug
game\pfs\bin\debug\pfs.exe
```

```bash
cmake --build game/pfs/build --config Release
game\pfs\bin\release\pfs.exe
```

`SDL2.dll` is copied next to `pfs.exe` automatically, so each `bin`
folder runs as it is and can be zipped up and shared.

In the Visual Studio IDE, use **File → Open → Folder** on `game/pfs`
(set `SDL2_DIR` in its CMake settings) and pick Debug or Release from
the configuration drop-down.

With MinGW (gcc on Windows) instead of Visual Studio, follow the Linux
steps, adding `-G "MinGW Makefiles"` and pointing `SDL2_DIR` at SDL2's
MinGW package (`SDL2-devel-2.32.10-mingw.zip`); Release still hides the
console. (Not yet tried.)

---

## 3. Assets

The assets are **packed and compiled into the executable** on every
build, so there is no separate data file to ship. You never run the
packer by hand: CMake re-packs whenever `pfs.manifest` or anything in
`assets/` changes.

### Adding an asset

1. Put the file in `assets/`.
2. Add a line for it to the right section of `pfs.manifest`. Paths are
   relative to the manifest, so they start with `assets/`:

   ```text
   image  sheet   assets/sheet.png
   image  ground  assets/ground.png  repeat
   grid   hero    sheet  16 16  8 15  0,0 1,0 0,0 2,0
   music  theme   assets/theme.ogg
   sound  jump    assets/jump.wav
   ```

3. Build (Debug or Release, as above).
4. Use it in the code by name, after the pack is loaded in `game_init`:

   ```c
   pfs_image       *sheet = pfs_pack_image(g->pack, "sheet");
   int n;
   const pfs_frame *hero  = pfs_pack_frames(g->pack, "hero", &n);
   pfs_music       *theme = pfs_pack_music(g->pack, "theme");
   pfs_sound       *jump  = pfs_pack_sound(g->pack, "jump");
   ```

   A name that isn't in the pack returns `NULL`.

If a manifest line is wrong (a missing file, an image that won't decode,
a frame outside its image, a duplicate name...), the build stops with
the manifest's file name, line number and the problem.

### Manifest lines

| Line | Meaning |
|---|---|
| `image <name> <file> [repeat] [smooth]` | PNG, BMP or TGA. `repeat` for tiling background/effect layers; `smooth` for bilinear filtering (default is crisp pixels). |
| `frame <set> <image> <x> <y> <w> <h> <hot_x> <hot_y>` | Add one frame to frame set `<set>`: a rectangle on `<image>` and its hotspot (the point placed at the sprite's x, y; usually the feet). |
| `grid <set> <image> <cw> <ch> <hot_x> <hot_y> <col,row>...` | Add frames cut from a grid of `cw`×`ch` cells, in the order listed. |
| `music <name> <file>` | OGG Vorbis (recommended) or WAV. Streamed while it plays. |
| `sound <name> <file>` | WAV or OGG, decoded at load; keep them short. Also numbered 0, 1, 2… in manifest order. |
| `data <name> <file>` | Any file, stored as it is (`pfs_pack_data`). |

`#` starts a comment. `frame` and `grid` add to a set, so a set can be
built over several lines. Full details: `docs/ASSETS.md`.

Audio tips: make music OGG (`oggenc -q 4 -o out.ogg in.wav`, from
`vorbis-tools`); compressed WAVs (ADPCM etc.) are rejected, so convert
those to PCM WAV or OGG.

### Checking the pack by hand (optional)

The packer is built along with the game. To see what's in the pack,
write a `.pfs` copy somewhere and list it:

```bash
game/pfs/build/debug/pfs_engine/pfs_pack game/pfs/pfs.manifest /tmp/check.pfs
game/pfs/build/debug/pfs_engine/pfs_pack --list /tmp/check.pfs
```

On Windows the packer is
`game\pfs\build\pfs_engine\Debug\pfs_pack.exe`.

---

## 4. Adding source files

New `.c` / `.h` files go next to `main.c` and need adding to the
`add_executable(game ...)` line in `CMakeLists.txt`:

```cmake
add_executable(game main.c main.h player.c player.h)
```

The next build picks them up on every platform.

---

## More

* `docs/MANUAL.md` (and `.pdf`) — every engine command, with examples
* `docs/ENGINE.md` — how the engine works
* `docs/ASSETS.md` — manifests, the packer and the pack format
* `demos/walk` — a complete small game using most of the engine
