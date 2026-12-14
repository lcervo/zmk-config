/*
 * Copyright (c) 2025 Mariano Uvalle
 * SPDX-License-Identifier: MIT
 */

#define DT_DRV_COMPAT azoteq_iqs5xx

#include <stdlib.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "iqs5xx.h"

LOG_MODULE_REGISTER(iqs5xx, CONFIG_INPUT_LOG_LEVEL);

/*
 * lily58 fork: all work (events, setup, synthetic button release) runs on
 * this driver's own queue. Setup sleeps for ~400 ms and I2C transfers can
 * wait; on the system work queue that would hold up key scanning.
 */
#define IQS5XX_WORKQ_STACK_SIZE 1024
K_THREAD_STACK_DEFINE(iqs5xx_workq_stack, IQS5XX_WORKQ_STACK_SIZE);
static struct k_work_q iqs5xx_workq;
static bool iqs5xx_workq_started;

/*
 * lily58 fork: the trackpad is swappable with the trackball, so it may not
 * be plugged in, and it is powered from VCC, which may come on after this
 * driver starts. Setup is retried in the background instead of failing init
 * for good: quickly at first, then every IQS5XX_SETUP_RETRY_SLOW_MS.
 */
#define IQS5XX_SETUP_FIRST_DELAY_MS 100
#define IQS5XX_SETUP_RETRY_FAST_MS 1000
#define IQS5XX_SETUP_RETRY_SLOW_MS 10000
#define IQS5XX_SETUP_FAST_ATTEMPTS 10

/*
 * Number of I2C retry attempts and inter-attempt backoff.
 * Mirrors the Linux kernel iqs5xx driver's pattern (drivers/input/touchscreen/iqs5xx.c
 * IQS5XX_NUM_RETRIES = 10). Reason from the Linux comment: the IQS5xx chip's
 * comm-window protocol means the first I2C transaction outside an open window
 * can fail; the chip then clock-stretches/recovers and accepts the next attempt.
 * Without retry, isolated NACKs cause silent config failures (e.g. flip-x not
 * landing) on fast power cycles where the comm window timing is unfavorable.
 */
#define IQS5XX_I2C_RETRIES 10
#define IQS5XX_I2C_RETRY_BACKOFF_US 250

static int iqs5xx_i2c_write_with_retry(const struct device *dev,
                                       const uint8_t *buf, size_t len) {
    const struct iqs5xx_config *config = dev->config;
    int ret;
    for (int i = 0; i < IQS5XX_I2C_RETRIES; i++) {
        ret = i2c_write_dt(&config->i2c, buf, len);
        if (ret == 0) {
            return 0;
        }
        k_usleep(IQS5XX_I2C_RETRY_BACKOFF_US);
    }
    return ret;
}

static int iqs5xx_i2c_write_read_with_retry(const struct device *dev,
                                            const uint8_t *tx_buf, size_t tx_len,
                                            uint8_t *rx_buf, size_t rx_len) {
    const struct iqs5xx_config *config = dev->config;
    int ret;
    for (int i = 0; i < IQS5XX_I2C_RETRIES; i++) {
        ret = i2c_write_read_dt(&config->i2c, tx_buf, tx_len, rx_buf, rx_len);
        if (ret == 0) {
            return 0;
        }
        k_usleep(IQS5XX_I2C_RETRY_BACKOFF_US);
    }
    return ret;
}

/*
 * Reads do NOT use retry. Runtime work-handler reads are expected to
 * occasionally NACK at end-of-comm-window — the driver handles this by
 * jumping to end_comm and waiting for the next RDY interrupt. Retrying
 * here would burn ~2.5ms per failed read, saturating the work queue
 * during chip transient states (e.g. post-fast-power-cycle ATI) and
 * causing the cursor to stop responding entirely. Single-shot reads
 * preserve the driver's intended fail-fast behavior.
 */
static int iqs5xx_read_reg16(const struct device *dev, uint16_t reg, uint16_t *val) {
    const struct iqs5xx_config *config = dev->config;
    uint8_t buf[2];
    uint8_t reg_buf[2] = {reg >> 8, reg & 0xFF};
    int ret;

    ret = i2c_write_read_dt(&config->i2c, reg_buf, sizeof(reg_buf), buf, sizeof(buf));
    if (ret < 0) {
        return ret;
    }

    *val = (buf[0] << 8) | buf[1];
    return 0;
}

static int iqs5xx_read_reg8(const struct device *dev, uint16_t reg, uint8_t *val) {
    const struct iqs5xx_config *config = dev->config;
    uint8_t reg_buf[2] = {reg >> 8, reg & 0xFF};

    return i2c_write_read_dt(&config->i2c, reg_buf, sizeof(reg_buf), val, 1);
}

/*
 * Burst read N bytes starting at `reg`. The IQS5xx auto-increments the
 * register address within a comm window, so a single i2c_write_read_dt
 * pulls a contiguous block. Used in the work handler to read all per-event
 * status + relative-coordinate registers in one transaction instead of 6
 * separate reads — cuts I2C-on-the-wire time substantially and, more
 * importantly, eliminates per-transaction START/RESTART overhead. Less
 * time spent in the work handler = fewer coalesced/missed RDY events =
 * smoother tracking. Single-shot, no retry — same fail-fast philosophy
 * as the per-register reads.
 */
static int iqs5xx_read_burst(const struct device *dev, uint16_t reg, uint8_t *buf, size_t len) {
    const struct iqs5xx_config *config = dev->config;
    uint8_t reg_buf[2] = {reg >> 8, reg & 0xFF};

    return i2c_write_read_dt(&config->i2c, reg_buf, sizeof(reg_buf), buf, len);
}

/*
 * Writes DO use retry. Setup_device writes happen once at init and the
 * comm-window-timing-NACK they may hit benefits from a few retries to
 * survive a transient closed window. The wasted time on failure is
 * absorbed in the one-time init path, not the runtime hot loop.
 */
static int iqs5xx_write_reg16(const struct device *dev, uint16_t reg, uint16_t val) {
    uint8_t buf[4] = {reg >> 8, reg & 0xFF, val >> 8, val & 0xFF};

    return iqs5xx_i2c_write_with_retry(dev, buf, sizeof(buf));
}

static int iqs5xx_write_reg8(const struct device *dev, uint16_t reg, uint8_t val) {
    uint8_t buf[3] = {reg >> 8, reg & 0xFF, val};

    return iqs5xx_i2c_write_with_retry(dev, buf, sizeof(buf));
}

static int iqs5xx_end_comm_window(const struct device *dev) {
    /* End-comm window deliberately NACKs by chip-protocol design — don't
     * retry, just send once. Driver callers ignore the return value. */
    const struct iqs5xx_config *config = dev->config;
    uint8_t buf[3] = {IQS5XX_END_COMM_WINDOW >> 8, IQS5XX_END_COMM_WINDOW & 0xFF, 0x00};

    return i2c_write_dt(&config->i2c, buf, sizeof(buf));
}

static void iqs5xx_button_release_work_handler(struct k_work *work) {
    struct k_work_delayable *dwork = k_work_delayable_from_work(work);
    struct iqs5xx_data *data = CONTAINER_OF(dwork, struct iqs5xx_data, button_release_work);

    // TODO: This loop should only deactivate one button.
    // Log a warning when that is not the case.
    /* lily58 fork: 5 buttons (swipes press back/forward, 4 and 5). */
    for (int i = 0; i < 5; i++) {
        LOG_DBG("Releasing synthetic button");
        if (data->buttons_pressed & BIT(i)) {
            input_report_key(data->dev, INPUT_BTN_0 + i, 0, true, K_FOREVER);
            // Turn off the bit.
            // NOTE: This is a potential race.
            data->buttons_pressed &= ~BIT(i);
        }
    }
}

static void iqs5xx_work_handler(struct k_work *work) {
    struct iqs5xx_data *data = CONTAINER_OF(work, struct iqs5xx_data, work);
    const struct device *dev = data->dev;
    const struct iqs5xx_config *config = dev->config;
    uint8_t sys_info_0, sys_info_1, gesture_events_0, gesture_events_1;
    int16_t rel_x, rel_y;
    int ret;

    /*
     * Single burst read of all per-event status + relative-coordinate
     * registers (0x000D..0x0015, 9 bytes). Chip auto-increments the
     * register pointer within a comm window. Order on the wire:
     *
     *   buf[0] 0x000D GESTURE_EVENTS_0
     *   buf[1] 0x000E GESTURE_EVENTS_1
     *   buf[2] 0x000F SYSTEM_INFO_0
     *   buf[3] 0x0010 SYSTEM_INFO_1
     *   buf[4] 0x0011 NUM_FINGERS
     *   buf[5] 0x0012 REL_X high byte
     *   buf[6] 0x0013 REL_X low byte
     *   buf[7] 0x0014 REL_Y high byte
     *   buf[8] 0x0015 REL_Y low byte
     *
     * Replaces 6 separate i2c_write_read_dt calls. Saves ~5 START/RESTART
     * overheads per RDY cycle and shortens time-in-work-handler — the
     * direct cause of coalesced/missed RDY events that show up as jittery
     * tracking and "straight line" gaps where multiple samples were lost.
     *
     * SHOW_RESET is checked AFTER the burst so we still get a clean ack
     * path on chip-reset signaling — buf contents are nonsense in that
     * state but we just discard them and ack.
     */
    uint8_t buf[9];
    ret = iqs5xx_read_burst(dev, IQS5XX_GESTURE_EVENTS_0, buf, sizeof(buf));
    if (ret < 0) {
        LOG_ERR("Failed burst read of event registers: %d", ret);
        goto end_comm;
    }
    gesture_events_0 = buf[0];
    gesture_events_1 = buf[1];
    sys_info_0 = buf[2];
    sys_info_1 = buf[3];
    /* buf[4] = NUM_FINGERS — read but not currently consumed. */
    rel_x = (int16_t)((buf[5] << 8) | buf[6]);
    rel_y = (int16_t)((buf[7] << 8) | buf[8]);

    LOG_DBG("events %02x %02x info %02x %02x fingers %d rel %d,%d", gesture_events_0,
            gesture_events_1, sys_info_0, sys_info_1, buf[4], rel_x, rel_y);

    if (sys_info_0 & IQS5XX_SHOW_RESET) {
        /* lily58 fork: a reset chip has lost its configuration (gestures,
         * axes), so set it up again rather than only acknowledging. */
        LOG_WRN("Device reset detected, configuring it again");
        data->initialized = false;
        data->setup_attempts = 0;
        /* No reset pulse this time: pulsing would make the chip report a
         * reset again, and again, and never get to work. */
        data->skip_reset_pulse = true;
        k_work_reschedule_for_queue(&iqs5xx_workq, &data->setup_work, K_NO_WAIT);
        return;
    }

    /*
     * RR_MISSED is the chip's own "I had a sample ready but the host
     * didn't read in time" indicator. Log when it fires so we can see if
     * tracking jank correlates with chip-side drops vs MCU-side stalls.
     * Should be rare in steady state; non-rare = report rate too high
     * for the I2C+work-queue path or BLE backpressure.
     */
    if (sys_info_1 & IQS5XX_RR_MISSED) {
        LOG_WRN("Chip reports RR_MISSED — sample dropped");
    }

    /*
     * lily58 fork: laptop-style tap-and-drag. A tap presses the left button
     * and holds it for tap_drag_window before releasing it (see below). If a
     * finger touches down again within that window, the button stays held
     * while it moves, and is released when the finger lifts.
     */
    uint8_t fingers = buf[4];
    bool touch_started = fingers > 0 && data->prev_fingers == 0;
    data->prev_fingers = fingers;

    if (touch_started && config->tap_drag_window > 0 &&
        (data->buttons_pressed & BIT(0)) && !data->tap_dragging) {
        k_work_cancel_delayable(&data->button_release_work);
        data->tap_dragging = true;
        LOG_DBG("tap-drag: holding the left button");
    }
    if (data->tap_dragging && fingers == 0) {
        input_report_key(dev, INPUT_BTN_0, 0, true, K_FOREVER);
        data->buttons_pressed &= ~BIT(0);
        data->tap_dragging = false;
        LOG_DBG("tap-drag: released");
    }
    if (fingers < 2) {
        /* A two-finger swipe ends when the fingers lift. */
        data->swipe_acc = 0;
        data->swipe_y_total = 0;
        data->swipe_fired = false;
    }

    bool tp_movement = (sys_info_1 & IQS5XX_TP_MOVEMENT) != 0;
    bool scroll = (gesture_events_1 & IQS5XX_SCROLL) != 0;
    if (!scroll) {
        // Clear accumulators if we're not actively scrolling.
        data->scroll_x_acc = 0;
        data->scroll_y_acc = 0;
    }

    uint16_t button_code;
    bool button_pressed = false;
    if (gesture_events_0 & IQS5XX_SINGLE_TAP) {
        button_pressed = true;
        button_code = INPUT_BTN_0;
    } else if (gesture_events_1 & IQS5XX_TWO_FINGER_TAP) {
        button_pressed = true;
        button_code = INPUT_BTN_1;
    }

    bool hold_became_active = (gesture_events_0 & IQS5XX_PRESS_AND_HOLD) && !data->active_hold;
    bool hold_released = !(gesture_events_0 & IQS5XX_PRESS_AND_HOLD) && data->active_hold;

    /* rel_x/rel_y already pulled in the burst read above. */

    // Handle movement and gestures.
    //
    // Each one of these branches needs to send the last report it makes as
    // sync to ensure that the input subsystem processes things in order.
    if (hold_became_active) {
        LOG_INF("Hold became active");
        input_report_key(dev, LEFT_BUTTON_CODE, 1, true, K_FOREVER);
        data->active_hold = true;
    } else if (hold_released) {
        LOG_INF("Hold became inactive");
        input_report_key(dev, LEFT_BUTTON_CODE, 0, true, K_FOREVER);
        data->active_hold = false;
    } else if (button_pressed) {
        // Cancel any pending release.
        k_work_cancel_delayable(&data->button_release_work);

        // A button still held from an earlier tap: release it first, so a
        // quick second tap is a proper double click.
        if (data->buttons_pressed & BIT(button_code - INPUT_BTN_0)) {
            input_report_key(dev, button_code, 0, true, K_FOREVER);
            data->buttons_pressed &= ~BIT(button_code - INPUT_BTN_0);
        }

        // Press the button immediately.
        input_report_key(dev, button_code, 1, true, K_FOREVER);
        data->buttons_pressed |= BIT(button_code - INPUT_BTN_0);

        // Release it later: for a left-button tap after the tap-drag window
        // (a touch within it turns the tap into a drag), otherwise 100 ms.
        uint16_t hold_ms = (button_code == INPUT_BTN_0 && config->tap_drag_window > 0)
                               ? config->tap_drag_window
                               : 100;
        k_work_schedule_for_queue(&iqs5xx_workq, &data->button_release_work, K_MSEC(hold_ms));
    } else if (scroll) {
        // TODO: Expose this divisor.
        int16_t scroll_div = 32;

        // Only one scrolling direction is valid at a time.
        // End the communication right after reporting the movement.
        if (config->swipe_x) {
            /* lily58 fork: two fingers sideways = back/forward (mouse
             * buttons 4/5) once per swipe, instead of horizontal scroll.
             * Fingers moving right = back, as on a Mac trackpad. Only when
             * the gesture is mostly sideways: fingers scrolling up/down
             * always drift a little sideways too, and must keep scrolling. */
            data->swipe_acc += rel_x;
            data->swipe_y_total += abs(rel_y);
            if (!data->swipe_fired && abs(data->swipe_acc) >= config->swipe_distance &&
                abs(data->swipe_acc) > 2 * data->swipe_y_total) {
                uint16_t code = data->swipe_acc > 0 ? INPUT_BTN_3 : INPUT_BTN_4;
                LOG_DBG("two-finger swipe: %s", data->swipe_acc > 0 ? "back" : "forward");
                input_report_key(dev, code, 1, true, K_FOREVER);
                input_report_key(dev, code, 0, true, K_FOREVER);
                data->swipe_fired = true;
            }
            if (data->swipe_fired) {
                goto end_comm; /* no scrolling for the rest of a swipe */
            }
            rel_x = 0; /* sideways never scrolls: fall through to vertical */
        }
        if (rel_x != 0) {
            // By default the x axis is already "natural".
            if (!config->natural_scroll_x) {
                rel_x *= -1;
            }
            data->scroll_x_acc += rel_x;
            if (abs(data->scroll_x_acc) >= scroll_div) {
                input_report_rel(dev, INPUT_REL_HWHEEL, data->scroll_x_acc / scroll_div, true,
                                K_FOREVER);
                data->scroll_x_acc %= scroll_div;
            }
            goto end_comm;
        }
        if (rel_y != 0) {
            if (config->natural_scroll_y) {
                rel_y *= -1;
            }
            data->scroll_y_acc += rel_y;
            if (abs(data->scroll_y_acc) >= scroll_div) {
                input_report_rel(dev, INPUT_REL_WHEEL, data->scroll_y_acc / scroll_div, true,
                                 K_FOREVER);
                data->scroll_y_acc %= scroll_div;
            }

            goto end_comm;
        }
    } else if (tp_movement) {
        if (rel_x != 0 || rel_y != 0) {
            input_report_rel(dev, INPUT_REL_X, rel_x, false, K_FOREVER);
            input_report_rel(dev, INPUT_REL_Y, rel_y, true, K_FOREVER);
        }
    }

end_comm:
    // End communication window.
    iqs5xx_end_comm_window(dev);
}

static void iqs5xx_rdy_handler(const struct device *port, struct gpio_callback *cb,
                               gpio_port_pins_t pins) {
    struct iqs5xx_data *data = CONTAINER_OF(cb, struct iqs5xx_data, rdy_cb);

    /* lily58 fork: ignore RDY until set up (and while not plugged in). */
    if (data->initialized) {
        k_work_submit_to_queue(&iqs5xx_workq, &data->work);
    }
}

static int iqs5xx_setup_device(const struct device *dev) {
    const struct iqs5xx_config *config = dev->config;
    int ret;

    // ACK any pending reset signal first.
    //
    // After the NRST drive in iqs5xx_init (or any chip-side reset event),
    // the chip raises SHOW_RESET (bit 7 of SYS_INFO_0) and continues
    // firing RDY interrupts until the host acknowledges the reset by
    // writing ACK_RESET (bit 7 of SYSTEM_CONTROL_0 / register 0x0431).
    // Without this ack, the chip floods RDY events at high rate, the
    // work queue saturates, and BLE split forwarding starves — whole
    // keyboard appears to lock up. stelmakhdigital's TPS43 driver does
    // this handshake; AYM1607 had the ack write only inside the work
    // handler AFTER several register reads, so any read NACK skipped
    // it. We do it unconditionally first thing here. If chip wasn't
    // actually reset, the write is harmless (datasheet says ACK_RESET
    // bit is self-clearing).
    ret = iqs5xx_write_reg8(dev, IQS5XX_SYSTEM_CONTROL_0, IQS5XX_ACK_RESET);
    if (ret < 0) {
        LOG_ERR("Failed to ACK_RESET at setup: %d", ret);
        return ret;
    }
    k_msleep(10);

    // Clear SETUP_COMPLETE before any other config writes.
    //
    // The IQS5xx series treats register writes as advisory once SETUP_COMPLETE
    // is set: the chip continues using whatever configuration was active when
    // the bit was set, ignoring subsequent writes. On a fast power-cycle (e.g.
    // brief USB unplug/replug, MCU reset without full chip POR) the chip can
    // wake with SETUP_COMPLETE retained from the previous session. Without
    // clearing it first, any config writes done here — including XY_CONFIG_0
    // (flip-x/flip-y/switch-xy) — silently no-op on the chip. Result: cursor
    // axes can come up wrong despite firmware being correct, and only a long
    // (10s+) full power cycle restores expected behavior.
    //
    // Writing 0 to SYSTEM_CONFIG_0 first guarantees the chip is in
    // configuration mode regardless of prior state. ~10ms settle gives the
    // chip time to acknowledge the mode change before subsequent writes.
    ret = iqs5xx_write_reg8(dev, IQS5XX_SYSTEM_CONFIG_0, 0);
    if (ret < 0) {
        LOG_ERR("Failed to clear SETUP_COMPLETE: %d", ret);
        return ret;
    }
    k_msleep(10);

    // Enable event mode and trackpad events.
    ret = iqs5xx_write_reg8(dev, IQS5XX_SYSTEM_CONFIG_1,
                            IQS5XX_EVENT_MODE | IQS5XX_TP_EVENT | IQS5XX_GESTURE_EVENT);
    if (ret < 0) {
        LOG_ERR("Failed to configure event mode: %d", ret);
        return ret;
    }

    /* lily58 fork: only when set. The vendored defaults (bottom beta 5,
     * threshold 5) filtered slow movement so hard that the finger had to
     * travel about 1 mm before the pointer moved; QMK leaves both at the
     * chip's values. */
    if (config->bottom_beta >= 0) {
        ret = iqs5xx_write_reg8(dev, IQS5XX_BOTTOM_BETA, config->bottom_beta);
        if (ret < 0) {
            LOG_ERR("Failed to set bottom beta: %d", ret);
            return ret;
        }
    }

    if (config->stationary_threshold >= 0) {
        ret = iqs5xx_write_reg8(dev, IQS5XX_STATIONARY_THRESH, config->stationary_threshold);
        if (ret < 0) {
            LOG_ERR("Failed to set bottom stationary threshold: %d", ret);
            return ret;
        }
    }

    /* Report rate. Skipped when 0 to preserve chip default. lily58 fork:
     * also for Idle-Touch and Idle, as QMK does: a finger that slows down
     * drops the chip to Idle-Touch, which reported only every 20 ms. */
    if (config->report_rate_active_ms > 0) {
        static const uint16_t rate_regs[] = {IQS5XX_REPORT_RATE_ACTIVE,
                                             IQS5XX_REPORT_RATE_IDLE_TOUCH,
                                             IQS5XX_REPORT_RATE_IDLE};
        for (int i = 0; i < ARRAY_SIZE(rate_regs); i++) {
            ret = iqs5xx_write_reg16(dev, rate_regs[i], config->report_rate_active_ms);
            if (ret < 0) {
                LOG_ERR("Failed to set report rate 0x%04x: %d", rate_regs[i], ret);
                return ret;
            }
        }
    }

    // TODO: Expose these through dts bindings.
    // Set filter settings with:
    // - IIR filter enabled
    // - MAV filter enabled
    // - IIR select disabled (dynamic IIR)
    // - ALP count filter enabled
    ret = iqs5xx_write_reg8(dev, IQS5XX_FILTER_SETTINGS,
                            IQS5XX_IIR_FILTER | IQS5XX_MAV_FILTER | IQS5XX_ALP_COUNT_FILTER);
    if (ret < 0) {
        LOG_ERR("Failed to configure filter settings: %d", ret);
        return ret;
    }

    uint8_t single_finger_gestures = 0;
    single_finger_gestures |= config->one_finger_tap ? IQS5XX_SINGLE_TAP : 0;
    single_finger_gestures |= config->press_and_hold ? IQS5XX_PRESS_AND_HOLD : 0;
    // Configure single finger gestures.
    ret = iqs5xx_write_reg8(dev, IQS5XX_SINGLE_FINGER_GESTURES_CONF, single_finger_gestures);
    if (ret < 0) {
        LOG_ERR("Failed to configure single finger gestures: %d", ret);
        return ret;
    }

    /* lily58 fork: how long and how far a touch may last/move and still
     * be a tap (and, followed by the hold time, a press and hold). */
    if (config->tap_time > 0) {
        ret = iqs5xx_write_reg16(dev, IQS5XX_TAP_TIME, config->tap_time);
        if (ret < 0) {
            LOG_ERR("Failed to configure the tap time: %d", ret);
            return ret;
        }
    }
    if (config->tap_distance > 0) {
        ret = iqs5xx_write_reg16(dev, IQS5XX_TAP_DISTANCE, config->tap_distance);
        if (ret < 0) {
            LOG_ERR("Failed to configure the tap distance: %d", ret);
            return ret;
        }
    }

    // Configure the hold time for the press and hold gesture.
    ret = iqs5xx_write_reg16(dev, IQS5XX_HOLD_TIME, config->press_and_hold_time);
    if (ret < 0) {
        LOG_ERR("Failed to configure the hold time: %d", ret);
        return ret;
    }

    uint8_t two_finger_gestures = 0;
    two_finger_gestures |= config->two_finger_tap ? IQS5XX_TWO_FINGER_TAP : 0;
    two_finger_gestures |= config->scroll ? IQS5XX_SCROLL : 0;
    // Configure multi finger gestures.
    ret = iqs5xx_write_reg8(dev, IQS5XX_MULTI_FINGER_GESTURES_CONF, two_finger_gestures);
    if (ret < 0) {
        LOG_ERR("Failed to configure multi finger gestures: %d", ret);
        return ret;
    }

    // Configure axes.
    uint8_t xy_config = 0;
    xy_config |= config->flip_x ? IQS5XX_FLIP_X : 0;
    xy_config |= config->flip_y ? IQS5XX_FLIP_Y : 0;
    xy_config |= config->switch_xy ? IQS5XX_SWITCH_XY_AXIS : 0;
    ret = iqs5xx_write_reg8(dev, IQS5XX_XY_CONFIG_0, xy_config);
    if (ret < 0) {
        LOG_ERR("Failed to configure axes: %d", ret);
        return ret;
    }

    // Configure system settings.
    ret = iqs5xx_write_reg8(dev, IQS5XX_SYSTEM_CONFIG_0, IQS5XX_SETUP_COMPLETE | IQS5XX_WDT);
    if (ret < 0) {
        LOG_ERR("Failed to configure system: %d", ret);
        return ret;
    }

    // End communication window.
    ret = iqs5xx_end_comm_window(dev);
    if (ret < 0) {
        LOG_ERR("Failed to end comm window during initialization: %d", ret);
        return ret;
    }

    return 0;
}

/* lily58 fork: reset and configure the chip; retried until it answers. */
static void iqs5xx_setup_work_handler(struct k_work *work) {
    struct k_work_delayable *dwork = k_work_delayable_from_work(work);
    struct iqs5xx_data *data = CONTAINER_OF(dwork, struct iqs5xx_data, setup_work);
    const struct device *dev = data->dev;
    const struct iqs5xx_config *config = dev->config;
    int ret;

    data->initialized = false;
    data->setup_attempts++;

    if (config->reset_gpio.port && !data->skip_reset_pulse) {
        // Reset the device.
        // Hold NRST asserted for 10ms (datasheet specifies >=150us), then
        // release and wait 250ms for the chip's internal ATI calibration
        // (~150ms worst case) so setup writes aren't NACKed during it.
        gpio_pin_set_dt(&config->reset_gpio, 1);
        k_msleep(10);
        gpio_pin_set_dt(&config->reset_gpio, 0);
        k_msleep(250);
    }

    data->skip_reset_pulse = false;

    // Wait for device to be ready.
    k_msleep(100);

    /* Talk to the chip during a communication window (RDY high): until
     * setup it streams, so RDY pulses every report cycle (~10 ms). */
    bool rdy_seen = false;
    for (int i = 0; i < 100; i++) {
        if (gpio_pin_get_dt(&config->rdy_gpio) > 0) {
            rdy_seen = true;
            break;
        }
        k_msleep(1);
    }

    ret = iqs5xx_setup_device(dev);
    if (ret < 0) {
        /* Not plugged in (or not powered yet): try again later. Log the first
         * 30 failures (the first minutes, so a USB log opened after boot still
         * shows them), not forever: an absent trackpad must not flood the log. */
        if (data->setup_attempts <= 30) {
            LOG_WRN("IQS5xx trackpad not answering (attempt %d, err %d, RDY %s), will keep "
                    "trying",
                    data->setup_attempts, ret, rdy_seen ? "seen" : "never high");
        }
        k_work_reschedule_for_queue(
            &iqs5xx_workq, &data->setup_work,
            K_MSEC(data->setup_attempts < IQS5XX_SETUP_FAST_ATTEMPTS ? IQS5XX_SETUP_RETRY_FAST_MS
                                                                     : IQS5XX_SETUP_RETRY_SLOW_MS));
        return;
    }

    data->active_hold = false;
    data->scroll_x_acc = 0;
    data->scroll_y_acc = 0;
    data->initialized = true;
    LOG_INF("IQS5xx trackpad initialized (attempt %d, RDY %s)", data->setup_attempts,
            rdy_seen ? "seen" : "never high");

    /* A RDY edge during setup was ignored: if the chip is already waiting
     * for us, read it now, or it would never raise RDY again. */
    if (gpio_pin_get_dt(&config->rdy_gpio) > 0) {
        k_work_submit_to_queue(&iqs5xx_workq, &data->work);
    }
}

static int iqs5xx_init(const struct device *dev) {
    const struct iqs5xx_config *config = dev->config;
    struct iqs5xx_data *data = dev->data;
    int ret;

    if (!i2c_is_ready_dt(&config->i2c)) {
        LOG_ERR("I2C device not ready");
        return -ENODEV;
    }

    if (!iqs5xx_workq_started) {
        k_work_queue_start(&iqs5xx_workq, iqs5xx_workq_stack,
                           K_THREAD_STACK_SIZEOF(iqs5xx_workq_stack),
                           CONFIG_SYSTEM_WORKQUEUE_PRIORITY, NULL);
        k_thread_name_set(&iqs5xx_workq.thread, "iqs5xx");
        iqs5xx_workq_started = true;
    }

    data->dev = dev;
    data->initialized = false;
    k_work_init(&data->work, iqs5xx_work_handler);
    k_work_init_delayable(&data->button_release_work, iqs5xx_button_release_work_handler);
    k_work_init_delayable(&data->setup_work, iqs5xx_setup_work_handler);

    // Configure reset GPIO if available: released (chip running) until setup.
    if (config->reset_gpio.port) {
        if (!gpio_is_ready_dt(&config->reset_gpio)) {
            LOG_ERR("Reset GPIO not ready");
            return -ENODEV;
        }

        ret = gpio_pin_configure_dt(&config->reset_gpio, GPIO_OUTPUT_INACTIVE);
        if (ret < 0) {
            LOG_ERR("Failed to configure reset GPIO: %d", ret);
            return ret;
        }
    }

    // Configure RDY GPIO (devicetree flags add a pull-down, so the pin
    // doesn't float when the trackpad is unplugged).
    if (!gpio_is_ready_dt(&config->rdy_gpio)) {
        LOG_ERR("RDY GPIO not ready");
        return -ENODEV;
    }

    ret = gpio_pin_configure_dt(&config->rdy_gpio, GPIO_INPUT);
    if (ret < 0) {
        LOG_ERR("Failed to configure RDY GPIO: %d", ret);
        return ret;
    }

    gpio_init_callback(&data->rdy_cb, iqs5xx_rdy_handler, BIT(config->rdy_gpio.pin));
    ret = gpio_add_callback(config->rdy_gpio.port, &data->rdy_cb);
    if (ret < 0) {
        LOG_ERR("Failed to add RDY callback: %d", ret);
        return ret;
    }

    ret = gpio_pin_interrupt_configure_dt(&config->rdy_gpio, GPIO_INT_EDGE_RISING);
    if (ret < 0) {
        LOG_ERR("Failed to configure RDY interrupt: %d", ret);
        return ret;
    }

    // Reset and configure the chip in the background (see setup work).
    k_work_reschedule_for_queue(&iqs5xx_workq, &data->setup_work,
                                K_MSEC(IQS5XX_SETUP_FIRST_DELAY_MS));

    return 0;
}

// Replace CONFIG_INPUT_INIT_PRIORITY with the azoteq specific value.
#define IQS5XX_INIT(n)                                                                             \
    static struct iqs5xx_data iqs5xx_data_##n;                                                     \
    static const struct iqs5xx_config iqs5xx_config_##n = {                                        \
        .i2c = I2C_DT_SPEC_INST_GET(n),                                                            \
        .rdy_gpio = GPIO_DT_SPEC_INST_GET(n, rdy_gpios),                                           \
        .reset_gpio = GPIO_DT_SPEC_INST_GET_OR(n, reset_gpios, {0}),                               \
        .one_finger_tap = DT_INST_PROP(n, one_finger_tap),                                         \
        .press_and_hold = DT_INST_PROP(n, press_and_hold),                                         \
        .two_finger_tap = DT_INST_PROP(n, two_finger_tap),                                         \
        .scroll = DT_INST_PROP(n, scroll),                                                         \
        .natural_scroll_x = DT_INST_PROP(n, natural_scroll_x),                                     \
        .natural_scroll_y = DT_INST_PROP(n, natural_scroll_y),                                     \
        .press_and_hold_time = DT_INST_PROP_OR(n, press_and_hold_time, 250),                       \
        .tap_time = DT_INST_PROP_OR(n, tap_time, 0),                                               \
        .swipe_x = DT_INST_PROP(n, swipe_x),                                                       \
        .swipe_distance = DT_INST_PROP_OR(n, swipe_distance, 200),                                 \
        .tap_drag_window = DT_INST_PROP_OR(n, tap_drag_window, 0),                                 \
        .tap_distance = DT_INST_PROP_OR(n, tap_distance, 0),                                       \
        .switch_xy = DT_INST_PROP(n, switch_xy),                                                   \
        .flip_x = DT_INST_PROP(n, flip_x),                                                         \
        .flip_y = DT_INST_PROP(n, flip_y),                                                         \
        .bottom_beta = DT_INST_PROP_OR(n, bottom_beta, -1),                                        \
        .stationary_threshold = DT_INST_PROP_OR(n, stationary_threshold, -1),                      \
        .report_rate_active_ms = DT_INST_PROP_OR(n, report_rate_active_ms, 10),                    \
    };                                                                                             \
    DEVICE_DT_INST_DEFINE(n, iqs5xx_init, NULL, &iqs5xx_data_##n, &iqs5xx_config_##n, POST_KERNEL, \
                          CONFIG_INPUT_INIT_PRIORITY, NULL);

DT_INST_FOREACH_STATUS_OKAY(IQS5XX_INIT)
