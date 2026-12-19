#ifndef UI_MOUSE_H
#define UI_MOUSE_H

#include <stdint.h>

typedef struct {
    int x;
    int y;
    uint8_t buttons;      /* bit 0: left, bit 1: right, bit 2: middle */
    uint8_t prev_buttons;
    int ready;
} mouse_state_t;

void mouse_init(int screen_w, int screen_h);
void mouse_set_bounds(int screen_w, int screen_h);
void mouse_poll(void);
void mouse_get_state(mouse_state_t *out);

#endif