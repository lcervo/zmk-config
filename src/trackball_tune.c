/*
 * Trackball speed that can be changed from the keyboard.
 *
 * - Input processor "zmk,input-processor-trackball-tune": scales REL_X/REL_Y
 *   by a speed plus an acceleration that grows with the per-report count,
 *   keeping fractions between reports so slow rolls stay smooth.
 * - Behavior "zmk,behavior-trackball-tune" (&tbt): speed/accel up/down/reset.
 * - Values are saved with the settings subsystem and survive a restart.
 * - Central only: tells the right half when the precision layer is on, so
 *   its trackball LED (drivers/pim447, &tb_led) can change colour.
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdlib.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/input/input.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/util.h>
#include <zephyr/logging/log.h>

#include <drivers/behavior.h>
#include <drivers/input_processor.h>
#include <zmk/behavior.h>

#include <dt-bindings/trackball_tune.h>
#include <trackball_tune_changed.h>

LOG_MODULE_REGISTER(trackball_tune, CONFIG_ZMK_LOG_LEVEL);

#define PROC_NODE DT_INST(0, zmk_input_processor_trackball_tune)

#define DEFAULT_SPEED DT_PROP(PROC_NODE, default_speed)
#define SPEED_STEP DT_PROP(PROC_NODE, speed_step)
#define MIN_SPEED DT_PROP(PROC_NODE, min_speed)
#define MAX_SPEED DT_PROP(PROC_NODE, max_speed)
#define DEFAULT_ACCEL DT_PROP(PROC_NODE, default_accel)
#define ACCEL_STEP DT_PROP(PROC_NODE, accel_step)
#define MAX_ACCEL DT_PROP(PROC_NODE, max_accel)
/* Input counts per trackball tick: finer devices send several per tick. */
#define TICK_SCALE DT_PROP(PROC_NODE, tick_scale)

/* Largest per-event multiplier, in 1/16ths, so a hard flick can't overflow. */
#define MAX_FACTOR 4096

struct tune_values {
    uint16_t speed;
    uint16_t accel;
};

static struct tune_values tune = {.speed = DEFAULT_SPEED, .accel = DEFAULT_ACCEL};

ZMK_EVENT_IMPL(zmk_trackball_tune_changed);

struct zmk_trackball_tune_changed zmk_trackball_tune_state(void) {
    return (struct zmk_trackball_tune_changed){
        .speed_tenths = tune.speed * 10 / 16,
        .accel_level = tune.accel / ACCEL_STEP,
    };
}

static void raise_tune_changed(void) {
    raise_zmk_trackball_tune_changed(zmk_trackball_tune_state());
}

/* Leftover fractions per axis, in units of the last event's denominator. */
static int32_t remainder_x, remainder_y;

/*
 * Settings: load at boot, save a moment after the last change so a burst of
 * key presses writes flash once.
 */

#if IS_ENABLED(CONFIG_SETTINGS)

#define SETTINGS_KEY "tb_tune"

static int tune_settings_set(const char *name, size_t len, settings_read_cb read_cb,
                             void *cb_arg) {
    if (strcmp(name, "values") != 0) {
        return -ENOENT;
    }
    if (len != sizeof(struct tune_values)) {
        return -EINVAL;
    }

    struct tune_values loaded;
    int ret = read_cb(cb_arg, &loaded, sizeof(loaded));
    if (ret < 0) {
        return ret;
    }

    tune.speed = CLAMP(loaded.speed, MIN_SPEED, MAX_SPEED);
    tune.accel = MIN(loaded.accel, MAX_ACCEL);
    LOG_INF("loaded speed=%d accel=%d", tune.speed, tune.accel);
    return 0;
}

static int tune_settings_commit(void) {
    raise_tune_changed(); /* show the loaded values */
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(trackball_tune, SETTINGS_KEY, NULL, tune_settings_set,
                               tune_settings_commit, NULL);

static void tune_save_work_handler(struct k_work *work) {
    int ret = settings_save_one(SETTINGS_KEY "/values", &tune, sizeof(tune));
    if (ret < 0) {
        LOG_ERR("failed to save: %d", ret);
    }
}

static K_WORK_DELAYABLE_DEFINE(tune_save_work, tune_save_work_handler);

static void tune_changed(void) {
    LOG_INF("speed=%d accel=%d", tune.speed, tune.accel);
    raise_tune_changed();
    k_work_reschedule(&tune_save_work, K_SECONDS(3));
}

#else

static void tune_changed(void) {
    LOG_INF("speed=%d accel=%d", tune.speed, tune.accel);
    raise_tune_changed();
}

#endif /* IS_ENABLED(CONFIG_SETTINGS) */

/*
 * Input processor
 */

#define DT_DRV_COMPAT zmk_input_processor_trackball_tune

static int tune_handle_event(const struct device *dev, struct input_event *event, uint32_t param1,
                             uint32_t param2, struct zmk_input_processor_state *state) {
    if (event->type != INPUT_EV_REL ||
        (event->code != INPUT_REL_X && event->code != INPUT_REL_Y)) {
        return ZMK_INPUT_PROC_CONTINUE;
    }

    int32_t *remainder = (event->code == INPUT_REL_X) ? &remainder_x : &remainder_y;
    int32_t value = event->value;
    int32_t count = abs(value);

    /* Speed and acceleration are per trackball tick; a tick is TICK_SCALE
     * counts, so a finer device (the trackpad) keeps its full resolution. */
    int32_t factor = tune.speed;
    if (count > TICK_SCALE) {
        int32_t over = MIN(count - TICK_SCALE, 64 * TICK_SCALE);
        factor += tune.accel * over * over / (TICK_SCALE * TICK_SCALE);
    }
    factor = MIN(factor, MAX_FACTOR);

    int32_t num = (param1 > 0) ? param1 : 1;
    int32_t den = 16 * TICK_SCALE * ((param2 > 0) ? param2 : 1);

    /* Drop a leftover from the opposite direction so reversing is immediate. */
    if ((value > 0 && *remainder < 0) || (value < 0 && *remainder > 0)) {
        *remainder = 0;
    }

    int32_t total = value * factor * num + *remainder;
    int32_t out = total / den;
    *remainder = total - out * den;

    event->value = CLAMP(out, INT16_MIN, INT16_MAX);
    return ZMK_INPUT_PROC_CONTINUE;
}

static struct zmk_input_processor_driver_api tune_processor_api = {
    .handle_event = tune_handle_event,
};

#define TUNE_PROCESSOR_INST(n)                                                                     \
    DEVICE_DT_INST_DEFINE(n, NULL, NULL, NULL, NULL, POST_KERNEL,                                  \
                          CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &tune_processor_api);

DT_INST_FOREACH_STATUS_OKAY(TUNE_PROCESSOR_INST)

#undef DT_DRV_COMPAT

/*
 * Behavior (&tbt)
 */

#define DT_DRV_COMPAT zmk_behavior_trackball_tune

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)

static const struct behavior_parameter_value_metadata tune_values_metadata[] = {
    {.value = TB_SPD_UP, .display_name = "Speed Up", .type = BEHAVIOR_PARAMETER_VALUE_TYPE_VALUE},
    {.value = TB_SPD_DN,
     .display_name = "Speed Down",
     .type = BEHAVIOR_PARAMETER_VALUE_TYPE_VALUE},
    {.value = TB_ACC_UP,
     .display_name = "Acceleration Up",
     .type = BEHAVIOR_PARAMETER_VALUE_TYPE_VALUE},
    {.value = TB_ACC_DN,
     .display_name = "Acceleration Down",
     .type = BEHAVIOR_PARAMETER_VALUE_TYPE_VALUE},
    {.value = TB_RESET,
     .display_name = "Reset Speed",
     .type = BEHAVIOR_PARAMETER_VALUE_TYPE_VALUE},
};

static const struct behavior_parameter_metadata_set tune_metadata_set = {
    .param1_values = tune_values_metadata,
    .param1_values_len = ARRAY_SIZE(tune_values_metadata),
};

static const struct behavior_parameter_metadata tune_metadata = {
    .sets_len = 1,
    .sets = &tune_metadata_set,
};

#endif /* IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA) */

static int on_tune_binding_pressed(struct zmk_behavior_binding *binding,
                                   struct zmk_behavior_binding_event event) {
    switch (binding->param1) {
    case TB_SPD_UP:
        tune.speed = MIN(tune.speed + SPEED_STEP, MAX_SPEED);
        break;
    case TB_SPD_DN:
        tune.speed = MAX(tune.speed - SPEED_STEP, MIN_SPEED);
        break;
    case TB_ACC_UP:
        tune.accel = MIN(tune.accel + ACCEL_STEP, MAX_ACCEL);
        break;
    case TB_ACC_DN:
        tune.accel = (tune.accel > ACCEL_STEP) ? tune.accel - ACCEL_STEP : 0;
        break;
    case TB_RESET:
        tune.speed = DEFAULT_SPEED;
        tune.accel = DEFAULT_ACCEL;
        break;
    default:
        LOG_ERR("unknown trackball tune command %d", binding->param1);
        return -ENOTSUP;
    }

    tune_changed();
    return ZMK_BEHAVIOR_OPAQUE;
}

static int on_tune_binding_released(struct zmk_behavior_binding *binding,
                                    struct zmk_behavior_binding_event event) {
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api tune_behavior_api = {
    .binding_pressed = on_tune_binding_pressed,
    .binding_released = on_tune_binding_released,
#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)
    .parameter_metadata = &tune_metadata,
#endif
};

BEHAVIOR_DT_INST_DEFINE(0, NULL, NULL, NULL, NULL, POST_KERNEL,
                        CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &tune_behavior_api);

#endif /* DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT) */

#undef DT_DRV_COMPAT

/*
 * Trackball LED mode (central side). The LED is on the peripheral, which
 * doesn't know the layer state, so tell it through its &tb_led behavior
 * whenever the precision layer changes. Re-send every few seconds as well:
 * a write while the peripheral is (re)connecting is lost, and ZMK raises no
 * event on the central when the link is ready again.
 */

#if IS_ENABLED(CONFIG_ZMK_SPLIT) && IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL) &&                  \
    DT_HAS_COMPAT_STATUS_OKAY(zmk_behavior_trackball_led)

#include <zmk/event_manager.h>
#include <zmk/events/layer_state_changed.h>
#include <zmk/keymap.h>
#include <zmk/split/central.h>

#define LED_NODE DT_INST(0, zmk_behavior_trackball_led)
#define LED_RESEND_INTERVAL K_SECONDS(3)

static void led_send_work_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(led_send_work, led_send_work_handler);

static void led_send_work_handler(struct k_work *work) {
    uint32_t mode = TB_LED_NORMAL;
#if DT_NODE_HAS_PROP(LED_NODE, mouse_layer)
    if (zmk_keymap_layer_active(DT_PROP(LED_NODE, mouse_layer))) {
        mode = TB_LED_MOUSE;
    } else
#endif
        if (zmk_keymap_layer_active(DT_PROP(LED_NODE, precision_layer))) {
        mode = TB_LED_PRECISION;
    }

    struct zmk_behavior_binding binding = {
        .behavior_dev = DEVICE_DT_NAME(LED_NODE),
        .param1 = mode,
    };
    struct zmk_behavior_binding_event event = {
        .layer = 0,
        .position = 0,
        .timestamp = k_uptime_get(),
    };

    /* Send to every peripheral: only the one with the trackball (the right
     * half) has &tb_led, the others (narfpad) just ignore it. */
    for (uint8_t source = 0; source < CONFIG_ZMK_SPLIT_BLE_CENTRAL_PERIPHERALS; source++) {
        zmk_split_central_invoke_behavior(source, &binding, event, true);
    }

    k_work_reschedule(&led_send_work, LED_RESEND_INTERVAL);
}

static int led_layer_listener(const zmk_event_t *eh) {
    k_work_reschedule(&led_send_work, K_NO_WAIT);
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(trackball_led, led_layer_listener);
ZMK_SUBSCRIPTION(trackball_led, zmk_layer_state_changed);

static int led_sender_init(void) {
    k_work_reschedule(&led_send_work, LED_RESEND_INTERVAL);
    return 0;
}

SYS_INIT(led_sender_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);

#endif /* central with a &tb_led node */
