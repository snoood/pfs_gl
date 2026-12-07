/*
 * pfs_stb.c - compiles the vendored single-file libraries once.
 * Shared by the engine and tools/pfs_pack.
 *   third_party/stb/stb_image.h   v2.30  (public domain / MIT)
 *   third_party/stb/stb_vorbis.c  v1.22  (public domain / MIT)
 */
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#if !defined(__clang__) /* GCC-only warning; clang errors on unknown groups */
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#endif

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#include "stb_image.h"

#include "stb_vorbis.c"
