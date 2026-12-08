/*
 * Lily58 layer indices, shared by config/lily58.keymap and the trackball
 * listener in config/lily58_left.overlay. Keep in keymap order.
 */

#pragma once

#define BASE 0
#define FN 1
#define PRECISION 2
/* Fn+G toggles it: A S D click, F (held) scrolls, without holding Fn. */
#define MOUSE 3
/* Held with Fn+F (or F in mouse lock): the trackball scrolls. */
#define SCROLL 4
/* Narfpad turned to vertical (knob top left): toggled with Fn+Paste. */
#define NARF_V 5
/* Fn while vertical (conditional layer): Fn+Paste follows Paste. */
#define NARF_V_FN 6
