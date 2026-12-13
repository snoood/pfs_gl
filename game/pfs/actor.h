//
// Created by snoood on 12/9/26.
//

#ifndef PFS_ACTORS_H
#define PFS_ACTORS_H

#define ACTOR_LOOK_RIGHT 0
#define ACTOR_LOOK_DOWN 1
#define ACTOR_LOOK_LEFT 2
#define ACTOR_LOOK_UP 3

#define SPEED_PLAYER_WALK 2.0
#define SPEED_PLAYER_RUN 6.0
#define SPEED_DRONE 1.5
#define SPEED_DUMB_BTICH 1.0
#define SPEED_BIG_BAD 6.0

#define WEAPON_RIFLE 1
#define WEAPON_PLASMA 2

#define STARTING_AMMO_RIFLE 100
#define STARTING_AMMO_PLASMA 100
#define DAMAGE_RIFLE 1.0
#define DAMAGE_PLASMA 3.0
#define DAMAGE_DRONE 1.0
#define DAMAGE_BIG_BAD 3.0
#define FIRE_RATE_RIFLE 0.3
#define FIRE_RATE_PLASMA 0.05

#define OXYGEN_DAMAGE 1.0
#define RADIATION_DAMAGE_PLAYER 0.25
#define RADIATION_DAMAGE_DUMB_BITCH 0.5
#define RADIATION_DAMAGE_DRONE 10.0
#define RADIATION_DAMAGE_BIG_BAD 10.0

#define HEALTH_PLAYER 100.0
#define HEALTH_DRONE 50.0
#define HEALTH_DUMB_BITCH 25.0
#define HEALTH_BIG_BAD 100.0

#define ACTOR_STATUS_STANDING 0
#define ACTOR_STATUS_WALKING 1
#define ACTOR_STATUS_RUNNING 2
#define ACTOR_STATUS_ATTACKING 3
#define ACTOR_STATUS_DYING 4
#define ACTOR_STATUS_DEAD 5

typedef struct {
    int x;
    int y;
    unsigned int room_idx;
    unsigned char actor_direction; // ACTOR_LOOK_direction
    float hp; // health
    float walk_speed; // walk speed coef
    float run_speed; // run speed coef (equal to walk_speed in most cases)
    unsigned char status; // ACTOR_STATUS_something
    unsigned int counter; // cyclic value used to keep track of frames since status changed - inc'd per frame
    pfs_sprite *sprite; // init'd only when actor onscreen otherwise free and zero
} actor; // includes, bad_budes, dumb_bitch and big_bad

typedef struct {
    unsigned char type; // WEAPON_type
    unsigned short ammo;
} weapon_slot;

#endif //PFS_ACTORS_H
