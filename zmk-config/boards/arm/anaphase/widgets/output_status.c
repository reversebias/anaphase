/*
 * Copyright (c) 2020 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/kernel.h>

#include <zephyr/logging/log.h>
LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#include <zmk/display.h>
#include "output_status.h"
#include <zmk/event_manager.h>

/*
 * Per-host nicknames for the 5 BLE profiles — shown on the central directly,
 * and on the peripheral via the status relay. This table is the sole record
 * of the mapping — there is no upstream profile-naming feature (v0.3.0 has
 * an empty name slot in struct zmk_ble_profile, but nothing ever writes it).
 * Do not refactor away.
 */
// 8 visible chars max (64px / 8px UNSCII-8). Order must match the OS table
// in profile_os.h - edit both files if a profile changes purpose.
static const char name_array[8][9] = {
    {"WINDOWS1"},
    {"WINDOWS2"},
    {"MACOS 1"},
    {"MACOS 2"},
    {"LINUX 1"},
    {"LINUX 2"},
    {"PHONE"},
    {"TABLET"}
};

#if IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)

/*
 * Central half. At v0.3.0 the endpoint/BLE-profile APIs and their events are
 * compiled for the central only (zmk/app/CMakeLists.txt gates endpoints.c,
 * ble.c and their events behind (!ZMK_SPLIT || ZMK_SPLIT_ROLE_CENTRAL)),
 * so everything in this branch is central-only by construction.
 */

#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/events/ble_active_profile_changed.h>
#include <zmk/events/endpoint_changed.h>
#include <zmk/usb.h>
#include <zmk/ble.h>
#include <zmk/endpoints.h>

static sys_slist_t widgets = SYS_SLIST_STATIC_INIT(&widgets);

struct output_status_state {
    struct zmk_endpoint_instance selected_endpoint;
    bool active_profile_connected;
    bool active_profile_bonded;
};

static struct output_status_state get_state(const zmk_event_t *_eh) {
    return (struct output_status_state){
        .selected_endpoint = zmk_endpoints_selected(),
        .active_profile_connected = zmk_ble_active_profile_is_connected(),
        .active_profile_bonded = !zmk_ble_active_profile_is_open(),
    };
}

static void set_status_symbol(lv_obj_t *status_label, lv_obj_t *name_label,
                              struct output_status_state state) {
    char status_text[10] = "";
    char name_text[10] = "";

    switch (state.selected_endpoint.transport) {
    case ZMK_TRANSPORT_USB:
        snprintf(status_text, sizeof(status_text), "USB MODE");
        break;
    case ZMK_TRANSPORT_BLE:
        if (state.active_profile_bonded) {
            if (state.active_profile_connected) {
                snprintf(status_text, sizeof(status_text), "PAIRED");
            } else {
                snprintf(status_text, sizeof(status_text), "WAITING");
            }
        } else {
            snprintf(status_text, sizeof(status_text), "UNPAIRED");
        }
        snprintf(name_text, sizeof(name_text), "%s",
                 name_array[state.selected_endpoint.ble.profile_index]);
        break;
    }

    lv_label_set_text(status_label, status_text);
    lv_label_set_text(name_label, name_text);
}

static void output_status_update_cb(struct output_status_state state) {
    struct zmk_widget_output_status *widget;
    SYS_SLIST_FOR_EACH_CONTAINER(&widgets, widget, node) {
        set_status_symbol(widget->status_obj, widget->name_obj, state);
    }
}

ZMK_DISPLAY_WIDGET_LISTENER(widget_output_status, struct output_status_state,
                            output_status_update_cb, get_state)
ZMK_SUBSCRIPTION(widget_output_status, zmk_endpoint_changed);

ZMK_SUBSCRIPTION(widget_output_status, zmk_usb_conn_state_changed);
ZMK_SUBSCRIPTION(widget_output_status, zmk_ble_active_profile_changed);

#else /* peripheral */

/*
 * Peripheral half. The only connection state a v0.3.0 peripheral can see is
 * its split link to the central, so PAIRED/WAITING now reports that link —
 * which is what it effectively meant on this half in 2022 too (the old
 * "active profile" of a peripheral *was* its bond to the central).
 */

#include <zmk/split/bluetooth/peripheral.h>
#include <zmk/events/split_peripheral_status_changed.h>
#include "../peripheral_status_relay.h"

static sys_slist_t widgets = SYS_SLIST_STATIC_INIT(&widgets);

struct output_status_state {
    bool connected;
    bool relay_valid;
    uint8_t profile_index;
};

static struct output_status_state get_state(const zmk_event_t *_eh) {
    return (struct output_status_state){
        .connected = zmk_split_bt_peripheral_is_connected(),
        .relay_valid = peripheral_status_relay_valid(),
        .profile_index = peripheral_status_relay_profile_index(),
    };
}

static void set_status_symbol(lv_obj_t *status_label, lv_obj_t *name_label,
                              struct output_status_state state) {
    lv_label_set_text(status_label, state.connected ? "PAIRED" : "WAITING");

    // Name row: the central's active profile nickname, via the status relay.
    // Falls back to the static name until the first relay lands (or if the
    // central runs a build without the relay).
    if (state.relay_valid && state.profile_index < ARRAY_SIZE(name_array)) {
        lv_label_set_text(name_label, name_array[state.profile_index]);
    } else {
        lv_label_set_text(name_label, "ANAPHASE");
    }
}

static void output_status_update_cb(struct output_status_state state) {
    struct zmk_widget_output_status *widget;
    SYS_SLIST_FOR_EACH_CONTAINER(&widgets, widget, node) {
        set_status_symbol(widget->status_obj, widget->name_obj, state);
    }
}

ZMK_DISPLAY_WIDGET_LISTENER(widget_output_status, struct output_status_state,
                            output_status_update_cb, get_state)
ZMK_SUBSCRIPTION(widget_output_status, zmk_split_peripheral_status_changed);
ZMK_SUBSCRIPTION(widget_output_status, zmk_peripheral_status_relay_changed);

#endif /* IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL) */

int zmk_widget_output_status_init(struct zmk_widget_output_status *widget, lv_obj_t *parent) {
    widget->status_obj = lv_label_create(parent);
    widget->name_obj = lv_label_create(parent);

    lv_obj_set_size(widget->status_obj, 64, 10);
    lv_obj_set_size(widget->name_obj, 64, 10);

    sys_slist_append(&widgets, &widget->node);

    widget_output_status_init();
    return 0;
}

lv_obj_t *zmk_widget_output_status_obj(struct zmk_widget_output_status *widget) {
    return widget->status_obj;
}

lv_obj_t *zmk_widget_output_name_obj(struct zmk_widget_output_status *widget) {
    return widget->name_obj;
}
