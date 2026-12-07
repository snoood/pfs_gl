# pfs_gl

[![build](https://github.com/snoood/pfs_gl/actions/workflows/build.yml/badge.svg)](https://github.com/snoood/pfs_gl/actions/workflows/build.yml)

A small, system-agnostic 2.5D sprite engine in C and OpenGL, aimed at
16-bit-console-style games and presentations.

```bash
cmake -S . -B build
cmake --build build -j
./bin/demo_walk
```

Needs a C compiler, CMake ≥ 3.16, SDL2 development files
(`sudo apt install libsdl2-dev`) and OpenGL 3.3. Runs on Linux, Windows
and macOS. Tests: `ctest --test-dir build`. Every push is built and
tested on all three by GitHub Actions; ready-to-run builds can be
downloaded from each run's *Artifacts*.

The game lives in `game/pfs` and builds on its own (it pulls the engine
in from the root), as a Debug or Release build:

```bash
cmake -S game/pfs -B game/pfs/build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build game/pfs/build/debug -j
./game/pfs/bin/debug/pfs
```

Use `release` / `-DCMAKE_BUILD_TYPE=Release` for the optimised build. On
Windows (Visual Studio), configure once with `-A x64 -DSDL2_DIR=...` and
build with `--config Debug` or `--config Release`. See the top of
`game/pfs/CMakeLists.txt` for what each build type does.

* [docs/ENGINE.md](docs/ENGINE.md) – how the engine works and how to use it
* [docs/ASSETS.md](docs/ASSETS.md) – manifests, the `pfs_pack` asset packer, pack format
* [DEVELOPMENT_NOTES.md](DEVELOPMENT_NOTES.md) – brief, design decisions,
  status, dependencies, roadmap and open questions
