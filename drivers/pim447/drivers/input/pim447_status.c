/*
 * Copyright (c) 2024
 * SPDX-License-Identifier: MIT
 *
 * PIM447 status indicator.
 *
 * Drives the PIM447's onboard RGBW LED based on system events, providing
 * an unobtrusive status indicator that's visible even when underglow is
 * turned off.
 *
 * Indicators:
 *
 *   Normal             | blue solid         |
 *   Precision layer on | green solid        | set by the central via &tb_led
 *   Mouse lock on      | purple solid       | set by the central via &tb_led
 *   Battery 6-10%      | red, slow blink    | critical, charge now
 *   Battery <= 5%      | red, fast blink    | dead soon
 *
 * Battery warnings win over the mode colour. Above 10% the left screen's R
 * row shows the right half's battery instead.
 *
 * The indicator does NOT interfere with the trackball driver itself. The
 * driver's polling and movement logic continues to work normally; we only
 * touch the LED via the public pim447_set_led() API.
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>

#include <drivers/behavior.h>
#include <zmk/behavior.h>
#include <zmk/event_manager.h>
#include <zmk/events/battery_state_changed.h>

#include <dt-bindings/trackball_tune.h>

#include <drivers/input/pim447.h>

LOG_MODULE_REGISTER(pim447_status, CONFIG_PIM447_LOG_LEVEL);

/* Battery level thresholds (state-of-charge percentages) */
#define BAT_LEVEL_CRITICAL  10
#define BAT_LEVEL_DEAD       5

/* LED colors and brightness */
#define NORMAL_B     40     /* blue */
#define PRECISION_G  40     /* green */
#define MOUSE_R      30     /* purple = R + B */
#define MOUSE_B      40
#define CRIT_R      200     /* pure red for critical */

/* Blink periods (full on+off cycle in ms) */
#define BLINK_SLOW_MS  1000
#define BLINK_FAST_MS   300

static const struct device *trackball_dev;

/* Blinking state */
static struct k_work_delayable blink_work;
static bool     blink_active;
static bool     blink_phase_on;
static uint8_t  blink_r, blink_g, blink_b;
static uint32_t blink_period_ms;

static int set_led_safe(uint8_t r, uint8_t g, uint8_t b, uint8_t w)
{
    if (!trackball_dev || !device_is_ready(trackball_dev)) {
        return -ENODEV;
    }
    return pim447_set_led(trackball_dev, r, g, b, w);
}

static void blink_work_handler(struct k_work *work)
{
    if (!blink_active) {
        return;
    }
    blink_phase_on = !blink_phase_on;
    if (blink_phase_on) {
        set_led_safe(blink_r, blink_g, blink_b, 0);
    } else {
        set_led_safe(0, 0, 0, 0);
    }
    k_work_reschedule(&blink_work, K_MSEC(blink_period_ms / 2));
}

static void start_blink(uint8_t r, uint8_t g, uint8_t b, uint32_t period_ms)
{
    blink_active = true;
    blink_phase_on = false;
    blink_r = r;
    blink_g = g;
    blink_b = b;
    blink_period_ms = period_ms;
    k_work_reschedule(&blink_work, K_NO_WAIT);
}

static void stop_blink_and_set(uint8_t r, uint8_t g, uint8_t b, uint8_t w)
{
    blink_active = false;
    k_work_cancel_delayable(&blink_work);
    set_led_safe(r, g, b, w);
}

static uint8_t battery_pct = 100;  /* until the first battery event */
static uint32_t led_mode = TB_LED_NORMAL; /* from the central's &tb_led */

static void update_status(void)
{
    LOG_DBG("battery: %u%%, mode: %u", battery_pct, led_mode);

    if (battery_pct <= BAT_LEVEL_DEAD) {
        start_blink(CRIT_R, 0, 0, BLINK_FAST_MS);
    } else if (battery_pct <= BAT_LEVEL_CRITICAL) {
        start_blink(CRIT_R, 0, 0, BLINK_SLOW_MS);
    } else if (led_mode == TB_LED_MOUSE) {
        stop_blink_and_set(MOUSE_R, 0, MOUSE_B, 0);
    } else if (led_mode == TB_LED_PRECISION) {
        stop_blink_and_set(0, PRECISION_G, 0, 0);
    } else {
        stop_blink_and_set(0, 0, NORMAL_B, 0);
    }
}

static int battery_listener(const zmk_event_t *eh)
{
    struct zmk_battery_state_changed *ev = as_zmk_battery_state_changed(eh);
    if (ev) {
        battery_pct = ev->state_of_charge;
        update_status();
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(pim447_status_battery, battery_listener);
ZMK_SUBSCRIPTION(pim447_status_battery, zmk_battery_state_changed);

static int pim447_status_init(void)
{
    trackball_dev = DEVICE_DT_GET(DT_NODELABEL(trackball));

    if (!device_is_ready(trackball_dev)) {
        LOG_ERR("PIM447 trackball not ready - status indicator disabled");
        return -ENODEV;
    }

    k_work_init_delayable(&blink_work, blink_work_handler);

    /* Updated by the first battery event and by the central's &tb_led. */
    update_status();

    LOG_INF("PIM447 status indicator active");
    return 0;
}

SYS_INIT(pim447_status_init, APPLICATION, 99);

/*
 * &tb_led behavior: the central invokes it on this half whenever its
 * precision layer turns on or off (and every few seconds to resync), see
 * src/trackball_tune.c in the config repo.
 */

#define DT_DRV_COMPAT zmk_behavior_trackball_led

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

static int on_led_binding_pressed(struct zmk_behavior_binding *binding,
                                  struct zmk_behavior_binding_event event)
{
    if (binding->param1 != led_mode) {
        led_mode = binding->param1;
        update_status();
    }
    return ZMK_BEHAVIOR_OPAQUE;
}

static int on_led_binding_released(struct zmk_behavior_binding *binding,
                                   struct zmk_behavior_binding_event event)
{
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api led_behavior_api = {
    .binding_pressed = on_led_binding_pressed,
    .binding_released = on_led_binding_released,
};

BEHAVIOR_DT_INST_DEFINE(0, NULL, NULL, NULL, NULL, POST_KERNEL,
                        CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &led_behavior_api);

#endif /* DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT) */
