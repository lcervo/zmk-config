/*
 * Raised by src/trackball_tune.c when the trackball speed or acceleration
 * changes (and once after the saved values load), e.g. for the screen.
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <zephyr/kernel.h>
#include <zmk/event_manager.h>

struct zmk_trackball_tune_changed {
    uint16_t speed_tenths; /* pointer speed multiplier x10, e.g. 60 = 6.0x */
    uint8_t accel_level;   /* acceleration in key presses from none: 0, 1, 2... */
};

ZMK_EVENT_DECLARE(zmk_trackball_tune_changed);

/* The current values, in the same form as the event. */
struct zmk_trackball_tune_changed zmk_trackball_tune_state(void);
