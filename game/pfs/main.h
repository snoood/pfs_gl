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

#define FRAMES_PER_SECOND 30 // or 60? need calc for time -> frame -> time conversion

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
    pfs_layer **current_bg_layers; // update on enter room
    pfs_layer **current_fx_layers; // update on enter room
    pfs_light **current_lights; // update on enter room + muzzle flash

} game;

#include "event.c"

#endif
