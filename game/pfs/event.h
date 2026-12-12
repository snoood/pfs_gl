//
// Created by snoood on 12/12/26.
//

#ifndef PFS_EVENT_H
#define PFS_EVENT_H

typedef struct {
    unsigned char flag; // bool - event flag divvied out to triggers and onloads
    void (*fire)(); // event to fire when flag == TRUE
} event;

#endif //PFS_EVENT_H
