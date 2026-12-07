/*
 * Switch external power (VCC: nice!view screen) back on at every start.
 *
 * ZMK restores a saved &ext_power "off" at boot, so a single accidental
 * toggle leaves the screen dark across restarts and reflashes. Wait until
 * the saved settings have been applied, then turn it on again if needed.
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <drivers/ext_power.h>

LOG_MODULE_REGISTER(ext_power_on_boot, CONFIG_ZMK_LOG_LEVEL);

#define EXT_POWER_NODE DT_INST(0, zmk_ext_power_generic)

#if DT_NODE_HAS_STATUS(EXT_POWER_NODE, okay)

/* Check once a second until this long after boot: the saved state can be
 * applied at any point while ZMK starts up. With CONFIG_ZMK_EXT_POWER_KEEP_ON,
 * keep checking for good. */
#define CHECK_UNTIL_MS (CONFIG_ZMK_EXT_POWER_ON_AT_BOOT_DELAY_MS + 12000)

static void ext_power_on_work_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(ext_power_on_work, ext_power_on_work_handler);

static void ext_power_on_work_handler(struct k_work *work) {
    const struct device *ext_power = DEVICE_DT_GET(EXT_POWER_NODE);

    if (device_is_ready(ext_power) && ext_power_get(ext_power) <= 0) {
        LOG_WRN("external power is off after boot, turning it back on");
        int ret = ext_power_enable(ext_power);
        if (ret < 0) {
            LOG_ERR("failed to enable ext power: %d", ret);
        }
    }

    if (IS_ENABLED(CONFIG_ZMK_EXT_POWER_KEEP_ON) || k_uptime_get() < CHECK_UNTIL_MS) {
        k_work_reschedule(&ext_power_on_work, K_SECONDS(1));
    }
}

static int ext_power_on_boot_init(void) {
    k_work_schedule(&ext_power_on_work, K_MSEC(CONFIG_ZMK_EXT_POWER_ON_AT_BOOT_DELAY_MS));
    return 0;
}

SYS_INIT(ext_power_on_boot_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);

#endif
