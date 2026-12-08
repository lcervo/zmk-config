/*
 * Lily58 layer indices, shared by config/lily58.keymap and the trackball
 * listener in config/lily58_left.overlay. Keep in keymap order.
 */

#pragma once

#define BASE 0
#define FN 1
#define PRECISION 2
/* Turned on by the trackball itself (temp layer in lily58_left.overlay). */
#define MOUSE 3

/* Key positions the mouse layer uses or lets through without switching off:
 * A S D (the clicks), Shift, Ctrl, GUI, Alt, AltGr, right GUI. */
#define MOUSE_KEEP_POSITIONS 25 26 27 24 36 50 52 55 57
