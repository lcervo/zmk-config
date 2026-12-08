/*
 * Mouse lock panel: drawn in place of the WPM gauge (middle of the screen)
 * while the keymap's mouse layer is on, in inverted colours so it stands out.
 * Shows the trackball speed, acceleration and whether precision is on.
 */

#include <stdio.h>
#include <zephyr/kernel.h>
#include "mouse_lock.h"
#include "../assets/custom_fonts.h"

#define ROW_SPEED 24
#define ROW_ACCEL 38
#define ROW_PRECISION 52

static void draw_mouse_icon(lv_obj_t *canvas, int x, int y) {
    const int w = 13, h = 18;

    lv_draw_rect_dsc_t body_dsc;
    init_rect_dsc(&body_dsc, LVGL_FOREGROUND);
    body_dsc.bg_opa = LV_OPA_TRANSP;
    body_dsc.border_color = LVGL_BACKGROUND;
    body_dsc.border_width = 2;
    body_dsc.radius = 6;
    lv_canvas_draw_rect(canvas, x, y, w, h, &body_dsc);

    // Buttons: split down the middle, closed off below.
    lv_draw_line_dsc_t line_dsc;
    init_line_dsc(&line_dsc, LVGL_BACKGROUND, 1);
    const int mid_x = x + w / 2;
    const int buttons_y = y + 7;
    lv_point_t split[2] = {{mid_x, y + 1}, {mid_x, buttons_y}};
    lv_canvas_draw_line(canvas, split, 2, &line_dsc);
    lv_point_t bottom[2] = {{x + 1, buttons_y}, {x + w - 2, buttons_y}};
    lv_canvas_draw_line(canvas, bottom, 2, &line_dsc);
}

static void draw_row(lv_obj_t *canvas, int y, const char *name, const char *value) {
    lv_draw_label_dsc_t left_dsc;
    init_label_dsc(&left_dsc, LVGL_BACKGROUND, &pixel_operator_mono, LV_TEXT_ALIGN_LEFT);
    lv_canvas_draw_text(canvas, 2, y, 32, &left_dsc, name);

    lv_draw_label_dsc_t right_dsc;
    init_label_dsc(&right_dsc, LVGL_BACKGROUND, &pixel_operator_mono, LV_TEXT_ALIGN_RIGHT);
    lv_canvas_draw_text(canvas, 26, y, 40, &right_dsc, value);
}

void draw_mouse_lock_status(lv_obj_t *canvas, const struct status_state *state) {
    // Whole panel in the foreground colour.
    lv_draw_rect_dsc_t panel_dsc;
    init_rect_dsc(&panel_dsc, LVGL_FOREGROUND);
    lv_canvas_draw_rect(canvas, 0, 0, BUFFER_SIZE, BUFFER_SIZE, &panel_dsc);

    draw_mouse_icon(canvas, 3, 1);

    lv_draw_label_dsc_t title_dsc;
    init_label_dsc(&title_dsc, LVGL_BACKGROUND, &pixel_operator_mono, LV_TEXT_ALIGN_LEFT);
    lv_canvas_draw_text(canvas, 22, 4, 46, &title_dsc, "MOUSE");

    char text[8];
    // Whole numbers as "6x" (the usual case: speed moves in steps of 1x).
    if (state->tb_speed_tenths % 10 == 0) {
        snprintf(text, sizeof(text), "%dx", state->tb_speed_tenths / 10);
    } else {
        snprintf(text, sizeof(text), "%d.%dx", state->tb_speed_tenths / 10,
                 state->tb_speed_tenths % 10);
    }
    draw_row(canvas, ROW_SPEED, "SPD", text);

    snprintf(text, sizeof(text), "%d", state->tb_accel_level);
    draw_row(canvas, ROW_ACCEL, "ACC", text);

    draw_row(canvas, ROW_PRECISION, "PREC", state->precision ? "ON" : "OFF");
}
