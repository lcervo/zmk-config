/*
 * Remember the on/off state of selected layers across restarts.
 *
 * ZMK keeps layer state in RAM only, so a toggled layer (e.g. the narfpad's
 * vertical layout) is off again after every reboot or wake from deep sleep.
 * Layers listed in the "zmk,persistent-layers" node are saved a moment after
 * they change and switched back on once settings have loaded.
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <string.h>

#include <zmk/event_manager.h>
#include <zmk/events/layer_state_changed.h>
#include <zmk/keymap.h>

LOG_MODULE_REGISTER(persistent_layers, CONFIG_ZMK_LOG_LEVEL);

#define PL_NODE DT_INST(0, zmk_persistent_layers)
#define PL_COUNT DT_PROP_LEN(PL_NODE, layers)

static const uint8_t pl_layers[] = DT_PROP(PL_NODE, layers);

/* Bit i = pl_layers[i] is on. */
static uint32_t saved_state;
static bool restored;

static uint32_t current_state(void) {
    uint32_t state = 0;
    for (size_t i = 0; i < PL_COUNT; i++) {
        if (zmk_keymap_layer_active(pl_layers[i])) {
            state |= BIT(i);
        }
    }
    return state;
}

static void save_work_handler(struct k_work *work) {
    uint32_t state = current_state();
    if (state == saved_state) {
        return;
    }
    saved_state = state;
    int ret = settings_save_one("pl/state", &state, sizeof(state));
    if (ret < 0) {
        LOG_ERR("failed to save: %d", ret);
    }
}

static K_WORK_DELAYABLE_DEFINE(save_work, save_work_handler);

static void restore_work_handler(struct k_work *work) {
    for (size_t i = 0; i < PL_COUNT; i++) {
        if (saved_state & BIT(i)) {
            zmk_keymap_layer_activate(pl_layers[i]);
        }
    }
    restored = true;
}

static K_WORK_DELAYABLE_DEFINE(restore_work, restore_work_handler);

static int pl_settings_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg) {
    if (strcmp(name, "state") != 0) {
        return -ENOENT;
    }
    if (len != sizeof(saved_state)) {
        return -EINVAL;
    }
    int ret = read_cb(cb_arg, &saved_state, sizeof(saved_state));
    return ret < 0 ? ret : 0;
}

static int pl_settings_commit(void) {
    /* Settings are loaded: switch the saved layers back on, from a work item
     * so the keymap isn't touched from inside settings loading. */
    k_work_reschedule(&restore_work, K_MSEC(100));
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(persistent_layers, "pl", NULL, pl_settings_set, pl_settings_commit,
                               NULL);

static int pl_layer_listener(const zmk_event_t *eh) {
    /* Don't save the boot state before the saved one has been restored. */
    if (restored) {
        k_work_reschedule(&save_work, K_SECONDS(2));
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(persistent_layers, pl_layer_listener);
ZMK_SUBSCRIPTION(persistent_layers, zmk_layer_state_changed);
