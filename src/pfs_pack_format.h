/*
 * pfs_pack_format.h - on-disk layout of a .pfs asset pack (version 1).
 * Shared by the engine loader (src/pfs_pack.c) and the packer
 * (tools/pfs_pack/pfs_pack.c). All integers are little-endian.
 *
 *   Header      16 bytes   "PFSPACK1" | u32 version | u32 entry_count
 *   Directory   entry_count x 64 bytes:
 *                 char name[40] (NUL-terminated) | u32 type | u32 flags
 *                 | u64 offset | u64 size
 *   Data        blobs, each starting on a 16-byte boundary
 *
 * Entry types and their blob contents:
 *   IMAGE   the original PNG/BMP/TGA file bytes.
 *           flags: PFS_PACK_IMG_REPEAT, PFS_PACK_IMG_SMOOTH
 *   FRAMES  u32 count, then count x 28-byte records:
 *           u32 image (directory index of an IMAGE entry)
 *           i32 x, y, w, h, hot_x, hot_y
 *   MUSIC   the original OGG Vorbis or WAV file bytes (streamed in place)
 *   SOUND   the original WAV or OGG file bytes
 *   DATA    any file, verbatim
 *
 * A name is unique per type (an IMAGE and a FRAMES entry may share one).
 */
#ifndef PFS_PACK_FORMAT_H
#define PFS_PACK_FORMAT_H

#define PFS_PACK_MAGIC      "PFSPACK1"
#define PFS_PACK_VERSION    1
#define PFS_PACK_HEADER     16
#define PFS_PACK_DIRENT     64
#define PFS_PACK_NAME_MAX   40
#define PFS_PACK_FRAME_REC  28
#define PFS_PACK_ALIGN      16

enum {
    PFS_PACK_IMAGE  = 1,
    PFS_PACK_FRAMES = 2,
    PFS_PACK_MUSIC  = 3,
    PFS_PACK_SOUND  = 4,
    PFS_PACK_DATA   = 5
};

enum {
    PFS_PACK_IMG_REPEAT = 1 << 0,
    PFS_PACK_IMG_SMOOTH = 1 << 1
};

static inline unsigned pfs_rd32(const unsigned char *p)
{
    return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static inline unsigned long long pfs_rd64(const unsigned char *p)
{
    return (unsigned long long)pfs_rd32(p) | (unsigned long long)pfs_rd32(p + 4) << 32;
}

#endif
