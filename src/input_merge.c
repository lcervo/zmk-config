/*
 * "zmk,input-merge": reports the events of several input devices as its own,
 * so one zmk,input-split can carry them all to the central. ZMK v0.3.0's
 * central mis-discovers a second input split on the same peripheral (its
 * events never arrive), and the Lily58's right half has two pointing
 * devices: the PIM447 trackball and the TPS43 trackpad (swappable).
 *
 * Each source's REL_X/REL_Y can be multiplied, or divided (keeping the
 * remainder, so slow moves aren't lost), to bring the devices to a common
 * scale; other events pass through unchanged. Prefer multiplying the
 * coarser device: dividing the finer one throws its resolution away.
 *
 * SPDX-License-Identifier: MIT
 */

#define DT_DRV_COMPAT zmk_input_merge

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(input_merge, CONFIG_ZMK_LOG_LEVEL);

struct merge_source {
    int32_t multiplier;
    int32_t divisor;
    int32_t rem_x, rem_y;
};

static void merge_forward(const struct device *merge, struct merge_source *src,
                          struct input_event *evt) {
    int32_t value = evt->value;

    if (evt->type == INPUT_EV_REL && (evt->code == INPUT_REL_X || evt->code == INPUT_REL_Y)) {
        value *= src->multiplier;
        if (src->divisor > 1) {
            int32_t *rem = (evt->code == INPUT_REL_X) ? &src->rem_x : &src->rem_y;
            int32_t total = value + *rem;
            value = total / src->divisor;
            *rem = total % src->divisor;
        }
        value = CLAMP(value, INT16_MIN, INT16_MAX);
    }

    /* Always forward, even a 0: it may carry the sync of the report. Never
     * block: this runs in the input thread, which drains the queue. */
    input_report(merge, evt->type, evt->code, value, evt->sync, K_NO_WAIT);
}

#define MERGE_DIVISOR(n, i) DT_INST_PROP_BY_IDX(n, divisors, i)

#define MERGE_MULTIPLIER(n, i) DT_INST_PROP_BY_IDX(n, multipliers, i)

#define MERGE_SOURCE_INIT(i, n)                                                                    \
    {.multiplier =                                                                                 \
         COND_CODE_1(DT_INST_NODE_HAS_PROP(n, multipliers), (MERGE_MULTIPLIER(n, i)), (1)),         \
     .divisor = COND_CODE_1(DT_INST_NODE_HAS_PROP(n, divisors), (MERGE_DIVISOR(n, i)), (1))}

#define MERGE_SOURCE_CB(i, n)                                                                      \
    static void merge_cb_##n##_##i(struct input_event *evt) {                                      \
        merge_forward(DEVICE_DT_INST_GET(n), &merge_sources_##n[i], evt);                         \
    }                                                                                              \
    INPUT_CALLBACK_DEFINE(DEVICE_DT_GET(DT_INST_PHANDLE_BY_IDX(n, devices, i)), merge_cb_##n##_##i);

#define MERGE_INST(n)                                                                              \
    BUILD_ASSERT(DT_INST_PROP_LEN_OR(n, divisors, DT_INST_PROP_LEN(n, devices)) ==                 \
                     DT_INST_PROP_LEN(n, devices),                                                 \
                 "input-merge: one divisor per device");                                           \
    BUILD_ASSERT(DT_INST_PROP_LEN_OR(n, multipliers, DT_INST_PROP_LEN(n, devices)) ==              \
                     DT_INST_PROP_LEN(n, devices),                                                 \
                 "input-merge: one multiplier per device");                                        \
    static struct merge_source merge_sources_##n[] = {                                             \
        LISTIFY(DT_INST_PROP_LEN(n, devices), MERGE_SOURCE_INIT, (, ), n)};                        \
    DEVICE_DT_INST_DEFINE(n, NULL, NULL, NULL, NULL, POST_KERNEL, CONFIG_INPUT_INIT_PRIORITY,     \
                          NULL);                                                                   \
    LISTIFY(DT_INST_PROP_LEN(n, devices), MERGE_SOURCE_CB, (), n)

DT_INST_FOREACH_STATUS_OKAY(MERGE_INST)
