/*
 * Put keymap layers back into ZMK Studio's saved layer order.
 *
 * With ZMK Studio enabled, the order of layers is saved in settings
 * ("keymap/layer_order") the first time anything is saved from Studio. A
 * layer added to the keymap file after that has no place in the saved order,
 * so ZMK never looks at its bindings: a &tog/&mo to it switches it on (the
 * trackball, which only checks the layer state, notices) but its keys stay
 * those of the layers below. Here every layer of the keymap file that is
 * missing from the order is put back after the layer before it, and the
 * repaired order is saved once. Bindings changed in Studio are kept.
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <zmk/keymap.h>

LOG_MODULE_REGISTER(layer_order_repair, CONFIG_ZMK_LOG_LEVEL);

/* Layers in the keymap file that aren't "reserved" for Studio: IDs 0..n-1. */
#define STOCK_LAYERS (DT_FOREACH_CHILD_STATUS_OKAY(DT_INST(0, zmk_keymap), ZMK_LAYER_CHILD_LEN_PLUS_ONE) 0)

static int index_of(zmk_keymap_layer_id_t id) {
    for (int i = 0; i < ZMK_KEYMAP_LAYERS_LEN; i++) {
        if (zmk_keymap_layer_index_to_id(i) == id) {
            return i;
        }
    }
    return -1;
}

static void repair_work_handler(struct k_work *work) {
    bool changed = false;

    for (zmk_keymap_layer_id_t id = 0; id < STOCK_LAYERS; id++) {
        if (index_of(id) >= 0) {
            continue;
        }
        /* After the nearest lower layer that is in the order (Base is). */
        int at = 0;
        for (int lower = id - 1; lower >= 0; lower--) {
            int idx = index_of(lower);
            if (idx >= 0) {
                at = idx + 1;
                break;
            }
        }
        int ret = zmk_keymap_restore_layer(id, at);
        LOG_INF("layer %d was missing from the saved order: put back at %d (%d)", id, at, ret);
        changed = changed || ret == 0;
    }

    if (changed) {
        int ret = zmk_keymap_save_changes();
        if (ret < 0) {
            LOG_ERR("failed to save the repaired layer order: %d", ret);
        }
    }
}

static K_WORK_DELAYABLE_DEFINE(repair_work, repair_work_handler);

static int repair_settings_set(const char *name, size_t len, settings_read_cb read_cb,
                               void *cb_arg) {
    return -ENOENT; /* nothing stored under "lor" */
}

static int repair_settings_commit(void) {
    /* Runs once all settings are loaded (the saved order included). */
    k_work_reschedule(&repair_work, K_MSEC(50));
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(layer_order_repair, "lor", NULL, repair_settings_set,
                               repair_settings_commit, NULL);
