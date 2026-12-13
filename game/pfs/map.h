//
// Created by snoood on 12/9/26.
//

#ifndef PFS_MAP_H
#define PFS_MAP_H

#define DOORSTATE_CLOSED 0
#define DOORSTATE_OPENING 1
#define DOORSTATE_OPEN 2
#define DOORSTATE_CLOSING 3

#define SPEED_VERTICAL_X_COEF (-0.894) // multiplier applied to speed in x direction during downward motion
#define SPEED_VERTICAL_Y_COEF 0.447 // multiplier applied to speed in y direction during downward motion

typedef struct {
    unsigned char floor_no;
    unsigned int dest_room_idx;
    unsigned char dest_room_entry;
} lift_dest;

typedef struct {
    int x;
    int y;
    int entry_point_x_offset; // offset from x value for player entering room
    int entry_point_y_offset;
    unsigned char one_dimensional_room; // bool - if TRUE, cannot move up or down
    unsigned char enter_right; // bool FALSE normally - TRUE when entering from the right (need to change player direction)
    unsigned char entry_point_no; // entry point no. (ref'd by dest_room_entry to indicate where to enter room)
    unsigned char state; // DOORSTATE_something
    unsigned char frame; // sprite/image frame currently showing
    unsigned int dest_room_idx; // index of attached room
    unsigned char dest_room_entry; // room entry no.
    pfs_sprite *sprite; // init'd only when room loaded otherwise free and zero
} door;

typedef struct {
    int x;
    int y;
    int entry_point_x_offset; // offset from x value for player entering room
    int entry_point_y_offset;
    unsigned char entry_point_no;
    unsigned char state;
    unsigned char frame;
    lift_dest *dests; // list of attached rooms and room entry points
} lift;

typedef struct {
    int x;
    int y;
} area_point;

typedef struct {
    area_point *area_points; // area mapping the hotspot that can trigger an event
    unsigned char *ptr_flag; // pointer to an event flag
} event_trigger;

typedef struct {
    unsigned char layer; // layer layer no.
    pfs_image *image;
    float scroll_x; // parallax co-ef x
    float scroll_y;
} layer_info;

typedef struct {
    int x;
    int y;
    unsigned int color;
    float intensity;
    float radius;
} light_info;

typedef struct {
    door *left_doors;
    door *right_doors;
    door *top_doors;
    door *bottom_doors;
    lift *lifts;
    area_point *area_points;
    event_trigger *event_triggers;
    layer_info *backgrounds;
    layer_info *effects;
    light_info *lights;
    unsigned char *ptr_flag; // pointer to an event flag - fires when entering room
} room;

#endif //PFS_MAP_H
