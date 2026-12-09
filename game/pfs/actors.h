//
// Created by snoood on 12/9/26.
//

#ifndef PFS_ACTORS_H
#define PFS_ACTORS_H

#define ACTOR_LOOK_RIGHT 0
#define ACTOR_LOOK_DOWN 1
#define ACTOR_LOOK_LEFT 2
#define ACTOR_LOOK_UP 3

typedef struct {
    int x;
    int y;
    unsigned int room_idx;
    unsigned char actor_direction; // ACTOR_LOOK_direction
} actor; // includes, bad_budes, dumb_bitch and big_bad

#endif //PFS_ACTORS_H
