/*
 * Mouse lock panel: drawn in place of the WPM gauge (middle of the screen)
 * while the keymap's mouse layer is on, in inverted colours so it stands out.
 */

#include <zephyr/kernel.h>
#include "mouse_lock.h"
#include "../assets/custom_fonts.h"

void draw_mouse_lock_status(lv_obj_t *canvas, const struct status_state *state) {
    /* Whole panel in the foreground colour. */
    lv_draw_rect_dsc_t panel_dsc;
    init_rect_dsc(&panel_dsc, LVGL_FOREGROUND);
    lv_canvas_draw_rect(canvas, 0, 0, BUFFER_SIZE, BUFFER_SIZE, &panel_dsc);

    /* Mouse body: rounded outline. */
    const int body_x = 23, body_y = 3, body_w = 22, body_h = 31;
    lv_draw_rect_dsc_t body_dsc;
    init_rect_dsc(&body_dsc, LVGL_FOREGROUND);
    body_dsc.bg_opa = LV_OPA_TRANSP;
    body_dsc.border_color = LVGL_BACKGROUND;
    body_dsc.border_width = 2;
    body_dsc.radius = 10;
    lv_canvas_draw_rect(canvas, body_x, body_y, body_w, body_h, &body_dsc);

    /* Buttons: split down the middle, closed off below. */
    lv_draw_line_dsc_t line_dsc;
    init_line_dsc(&line_dsc, LVGL_BACKGROUND, 2);
    const int mid_x = body_x + body_w / 2;
    const int buttons_y = body_y + 12;
    lv_point_t split[2] = {{mid_x, body_y + 1}, {mid_x, buttons_y}};
    lv_canvas_draw_line(canvas, split, 2, &line_dsc);
    lv_point_t bottom[2] = {{body_x + 1, buttons_y}, {body_x + body_w - 2, buttons_y}};
    lv_canvas_draw_line(canvas, bottom, 2, &line_dsc);

    lv_draw_label_dsc_t label_dsc;
    init_label_dsc(&label_dsc, LVGL_BACKGROUND, &pixel_operator_mono, LV_TEXT_ALIGN_CENTER);
    lv_canvas_draw_text(canvas, 0, 38, BUFFER_SIZE, &label_dsc, "MOUSE");
    lv_canvas_draw_text(canvas, 0, 51, BUFFER_SIZE, &label_dsc, "LOCK");
}
