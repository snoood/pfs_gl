/*
 * main.h - shared definitions for the game.
 */
#ifndef GAME_MAIN_H
#define GAME_MAIN_H

#include "pfs/pfs.h"
#include "map.h"
#include "actor.h"
#include "event.h"

#define GAME_TITLE  "Project Firestart 2027"
#define TRUE 0xff
#define FALSE 0x00

/* Everything the game keeps between frames. */
typedef struct game {
    pfs_pack *pack;                /* assets (owned by the engine) */
    actor player;
    actor dumb_bitch;
    actor big_bad;
    actor *drones;
    room *rooms;
    unsigned char tape; // bool
    unsigned char id_card; // bool
    weapon_slot weapon_slots[2];
    unsigned char enable_controls; // bool
    event *events;
} game;

#endif
