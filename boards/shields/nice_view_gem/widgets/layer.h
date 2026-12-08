#pragma once

#include <lvgl.h>
#include "util.h"

struct layer_status_state {
    uint8_t index;
    const char *label;
    bool mouse_lock;
    bool precision;
};

void draw_layer_status(lv_obj_t *canvas, const struct status_state *state);