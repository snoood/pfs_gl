# pfs_gl

A small, system-agnostic 2.5D sprite engine in C and OpenGL, aimed at
16-bit-console-style games and presentations.

```bash
cmake -S . -B build
cmake --build build -j
./bin/demo_walk
```

Needs a C compiler, CMake ≥ 3.16, SDL2 development files
(`sudo apt install libsdl2-dev`) and OpenGL 3.3. Runs on Linux, Windows
and macOS. Tests: `ctest --test-dir build`.

* [docs/ENGINE.md](docs/ENGINE.md) – how the engine works and how to use it
* [docs/ASSETS.md](docs/ASSETS.md) – manifests, the `pfs_pack` asset packer, pack format
* [DEVELOPMENT_NOTES.md](DEVELOPMENT_NOTES.md) – brief, design decisions,
  status, dependencies, roadmap and open questions
