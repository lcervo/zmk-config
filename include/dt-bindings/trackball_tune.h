/*
 * Commands for the &tbt (trackball tune) behavior, see src/trackball_tune.c.
 * SPDX-License-Identifier: MIT
 */

#pragma once

#define TB_SPD_UP 0
#define TB_SPD_DN 1
#define TB_ACC_UP 2
#define TB_ACC_DN 3
#define TB_RESET 4

/* Trackball LED modes for the &tb_led behavior (set automatically, not for keys). */
#define TB_LED_NORMAL 0
#define TB_LED_PRECISION 1
#define TB_LED_MOUSE 2
