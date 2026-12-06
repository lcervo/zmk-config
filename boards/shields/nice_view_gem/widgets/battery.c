#include <zephyr/kernel.h>
#include "battery.h"
#include "../assets/custom_fonts.h"

LV_IMG_DECLARE(bolt);

#define SHOW_PERIPHERAL_BATTERY                                                                    \
    (IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL) &&                                                  \
     IS_ENABLED(CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING))

// Rows in the top canvas. The middle canvas (WPM gauge) covers it from y=44 down.
// pixel_operator_mono: line height 13, glyphs sit 2..10 px below the given y.
#if SHOW_PERIPHERAL_BATTERY
#define ROW_OWN 16
#define ROW_PERIPHERAL 30
#else
#define ROW_OWN 19
#endif

static void draw_level(lv_obj_t *canvas, int y, uint8_t level, bool charging) {
    lv_draw_label_dsc_t label_right_dsc;
    init_label_dsc(&label_right_dsc, LVGL_FOREGROUND, &pixel_operator_mono, LV_TEXT_ALIGN_RIGHT);

    char text[10] = {};
    sprintf(text, "%i%%", level);

    if (charging) {
        lv_draw_img_dsc_t img_dsc;
        lv_draw_img_dsc_init(&img_dsc);
        lv_canvas_draw_text(canvas, 26, y, 35, &label_right_dsc, text);
        lv_canvas_draw_img(canvas, 62, y + 2, &bolt, &img_dsc);
    } else {
        lv_canvas_draw_text(canvas, 26, y, 42, &label_right_dsc, text);
    }
}

void draw_battery_status(lv_obj_t *canvas, const struct status_state *state) {
    lv_draw_label_dsc_t label_left_dsc;
    init_label_dsc(&label_left_dsc, LVGL_FOREGROUND, &pixel_operator_mono, LV_TEXT_ALIGN_LEFT);

#if SHOW_PERIPHERAL_BATTERY
    lv_canvas_draw_text(canvas, 0, ROW_OWN, 25, &label_left_dsc, "L");
    draw_level(canvas, ROW_OWN, state->battery, state->charging);

    lv_canvas_draw_text(canvas, 0, ROW_PERIPHERAL, 25, &label_left_dsc, "R");
    if (state->peripheral_battery_known) {
        draw_level(canvas, ROW_PERIPHERAL, state->peripheral_battery, false);
    } else {
        lv_draw_label_dsc_t label_right_dsc;
        init_label_dsc(&label_right_dsc, LVGL_FOREGROUND, &pixel_operator_mono,
                       LV_TEXT_ALIGN_RIGHT);
        lv_canvas_draw_text(canvas, 26, ROW_PERIPHERAL, 42, &label_right_dsc, "--");
    }
#else
    lv_canvas_draw_text(canvas, 0, ROW_OWN, 25, &label_left_dsc, "BAT");
    draw_level(canvas, ROW_OWN, state->battery, state->charging);
#endif
}
