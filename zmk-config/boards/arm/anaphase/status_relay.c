/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: MIT
 *
 * Peripheral status relay. The right half cannot see layer or BLE-profile
 * state (endpoints.c/ble.c/keymap.c are central-only at ZMK v0.3.0, and the
 * split GATT service carries no such characteristic), so the central pushes
 * a snapshot over the stock RUN_BEHAVIOR channel by "invoking" the stat_rly
 * behavior on the peripheral — the same mechanism &bootloader locality uses.
 *
 * Wire format: behavior_dev = "stat_rly" (DT node name, <= 8 chars to fit
 * the 9-byte split payload field), param1 = layer id, param2 = profile index.
 *
 * Known limits (accepted, see zmk-next-steps.md §3):
 * - zmk_split_central_invoke_behavior is exported but undocumented; the
 *   v0.4 split-transport rework will likely require a re-port.
 * - Updates sent while the halves are disconnected are lost; a slow refresh
 *   timer (and every layer change) self-heals the stale display.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#include <zmk/behavior.h>
#include <zmk/event_manager.h>

#if IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)

/* ------------------------------------------------------------------ */
/* Central: watch layer/profile state, push snapshots to peripherals.  */
/* ------------------------------------------------------------------ */

#include <zmk/keymap.h>
#include <zmk/ble.h>
#include <zmk/split/central.h>
#include <zmk/events/layer_state_changed.h>
#include <zmk/events/ble_active_profile_changed.h>

#define RELAY_REFRESH_INTERVAL K_SECONDS(15)

static void send_status(struct k_work *work) {
    struct zmk_behavior_binding binding = {
        .behavior_dev = "stat_rly",
        .param1 = zmk_keymap_layer_index_to_id(zmk_keymap_highest_layer_active()),
        .param2 = zmk_ble_active_profile_index(),
    };
    struct zmk_behavior_binding_event event = {
        .position = 0,
        .timestamp = k_uptime_get(),
    };

    for (int i = 0; i < ZMK_SPLIT_CENTRAL_PERIPHERAL_COUNT; i++) {
        // Best-effort: fails harmlessly (-ENODEV/-ENOTCONN) while the
        // peripheral is away; the refresh timer catches it up on reconnect.
        zmk_split_central_invoke_behavior(i, &binding, event, true);
    }
}

static K_WORK_DELAYABLE_DEFINE(relay_work, send_status);

static void schedule_send(void) { k_work_reschedule(&relay_work, K_MSEC(20)); }

static int status_relay_listener(const zmk_event_t *eh) {
    schedule_send();
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(status_relay, status_relay_listener);
ZMK_SUBSCRIPTION(status_relay, zmk_layer_state_changed);
ZMK_SUBSCRIPTION(status_relay, zmk_ble_active_profile_changed);

static void relay_refresh(struct k_work *work) {
    send_status(work);
    k_work_schedule(k_work_delayable_from_work(work), RELAY_REFRESH_INTERVAL);
}

static K_WORK_DELAYABLE_DEFINE(relay_refresh_work, relay_refresh);

static int status_relay_init(void) {
    k_work_schedule(&relay_refresh_work, RELAY_REFRESH_INTERVAL);
    return 0;
}

SYS_INIT(status_relay_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);

#else /* peripheral */

/* ------------------------------------------------------------------ */
/* Peripheral: the stat_rly behavior stores the snapshot and raises a  */
/* local event for the display widgets.                                */
/* ------------------------------------------------------------------ */

#define DT_DRV_COMPAT anaphase_behavior_status_relay

#include <zephyr/device.h>
#include <drivers/behavior.h>
#include "peripheral_status_relay.h"

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

static struct {
    uint8_t layer_id;
    uint8_t profile_index;
    bool valid;
} relay_state;

bool peripheral_status_relay_valid(void) { return relay_state.valid; }
uint8_t peripheral_status_relay_layer_id(void) { return relay_state.layer_id; }
uint8_t peripheral_status_relay_profile_index(void) { return relay_state.profile_index; }

static int on_keymap_binding_pressed(struct zmk_behavior_binding *binding,
                                     struct zmk_behavior_binding_event event) {
    relay_state.layer_id = binding->param1;
    relay_state.profile_index = binding->param2;
    relay_state.valid = true;

    raise_zmk_peripheral_status_relay_changed((struct zmk_peripheral_status_relay_changed){
        .layer_id = relay_state.layer_id,
        .profile_index = relay_state.profile_index,
    });

    return ZMK_BEHAVIOR_OPAQUE;
}

static int on_keymap_binding_released(struct zmk_behavior_binding *binding,
                                      struct zmk_behavior_binding_event event) {
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api status_relay_driver_api = {
    .binding_pressed = on_keymap_binding_pressed,
    .binding_released = on_keymap_binding_released,
};

BEHAVIOR_DT_INST_DEFINE(0, NULL, NULL, NULL, NULL, POST_KERNEL,
                        CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &status_relay_driver_api);

#endif /* DT_HAS_COMPAT_STATUS_OKAY */

ZMK_EVENT_IMPL(zmk_peripheral_status_relay_changed);

#endif /* IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL) */
