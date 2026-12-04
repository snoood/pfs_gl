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

* [docs/ENGINE.md](docs/ENGINE.md) – how the engine works and how to use it
* [docs/ASSETS.md](docs/ASSETS.md) – manifests, the `pfs_pack` asset packer, pack format
* [DEVELOPMENT_NOTES.md](DEVELOPMENT_NOTES.md) – brief, design decisions,
  status, dependencies, roadmap and open questions
