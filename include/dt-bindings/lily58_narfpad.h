/*
 * Key positions of the Lily58 + narfpad split (left = central, right and
 * narfpad = peripherals). Shared by all three halves so that every half
 * numbers keys the same way; the keymap lists bindings in this order.
 *
 *   positions 0-57:  the Lily58 (upstream lily58.dtsi map, rows 0-4)
 *   positions 58-66: the narfpad's 3x3 keys, row by row (rows 5-7)
 *   position  67:    the narfpad's encoder button (row 8)
 *   positions 68-70: the left half's 3 mouse buttons under the screen, left
 *                    to right (row 9; left half only, see
 *                    dts/lily58_narfpad_halves.dtsi)
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <dt-bindings/zmk/matrix_transform.h>

#define LILY58_NARFPAD_ROWS 10
#define LILY58_NARFPAD_COLUMNS 16
/* The narfpad's own kscan rows start here in the shared map. */
#define NARFPAD_ROW_OFFSET 5
/* Row of the left half's mouse buttons in the shared map. */
#define LEFT_BUTTONS_ROW 9

#define LILY58_NARFPAD_MAP                                                                         \
RC(0,0) RC(0,1) RC(0,2) RC(0,3) RC(0,4) RC(0,5)                 RC(0,6) RC(0,7) RC(0,8) RC(0,9) RC(0,10) RC(0,11) \
RC(1,0) RC(1,1) RC(1,2) RC(1,3) RC(1,4) RC(1,5)                 RC(1,6) RC(1,7) RC(1,8) RC(1,9) RC(1,10) RC(1,11) \
RC(2,0) RC(2,1) RC(2,2) RC(2,3) RC(2,4) RC(2,5)                 RC(2,6) RC(2,7) RC(2,8) RC(2,9) RC(2,10) RC(2,11) \
RC(3,0) RC(3,1) RC(3,2) RC(3,3) RC(3,4) RC(3,5) RC(4,5) RC(4,6) RC(3,6) RC(3,7) RC(3,8) RC(3,9) RC(3,10) RC(3,11) \
                        RC(4,1) RC(4,2) RC(4,3) RC(4,4) RC(4,7) RC(4,8) RC(4,9) RC(4,10)                          \
RC(5,0) RC(5,1) RC(5,2)                                                                                           \
RC(6,0) RC(6,1) RC(6,2)                                                                                           \
RC(7,0) RC(7,1) RC(7,2)                                                                                           \
RC(8,0)                                                                                           \
RC(9,0) RC(9,1) RC(9,2)
