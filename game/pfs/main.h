/*
 * main.h - shared definitions for the game.
 */
#ifndef GAME_MAIN_H
#define GAME_MAIN_H

#include "pfs/pfs.h"

#define GAME_TITLE  "pfs"

/* Everything the game keeps between frames. */
typedef struct game {
    pfs_pack *pack;                /* assets (owned by the engine) */
} game;

#endif
