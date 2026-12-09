/*
 * main.h - shared definitions for the game.
 */
#ifndef GAME_MAIN_H
#define GAME_MAIN_H

#include "pfs/pfs.h"
#include "map.h"
#include "actors.h"

#define GAME_TITLE  "Project Firestart 2027"

/* Everything the game keeps between frames. */
typedef struct game {
    pfs_pack *pack;                /* assets (owned by the engine) */
} game;

#endif
