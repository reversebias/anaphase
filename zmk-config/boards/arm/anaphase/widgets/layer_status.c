/*
 * Copyright (c) 2020 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#include <zmk/display.h>
#include "layer_status.h"
#include <zmk/event_manager.h>

static sys_slist_t widgets = SYS_SLIST_STATIC_INIT(&widgets);

#if IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)

/* Central: layer state comes from the local keymap. */

#include <zmk/events/layer_state_changed.h>
#include <zmk/keymap.h>

struct layer_status_state {
    zmk_keymap_layer_index_t index;
    const char *label;
};

static void set_layer_symbol(lv_obj_t *label, struct layer_status_state state) {
    // v0.3.0 returns "" (not NULL) for an unnamed layer — check both.
    if (state.label == NULL || strlen(state.label) == 0) {
        lv_label_set_text(label, "BASE");
    } else {
        lv_label_set_text(label, state.label);
    }
}

static void layer_status_update_cb(struct layer_status_state state) {
    struct zmk_widget_layer_status *widget;
    SYS_SLIST_FOR_EACH_CONTAINER(&widgets, widget, node) { set_layer_symbol(widget->obj, state); }
}

static struct layer_status_state layer_status_get_state(const zmk_event_t *eh) {
    zmk_keymap_layer_index_t index = zmk_keymap_highest_layer_active();
    return (struct layer_status_state){
        .index = index, .label = zmk_keymap_layer_name(zmk_keymap_layer_index_to_id(index))};
}

ZMK_DISPLAY_WIDGET_LISTENER(widget_layer_status, struct layer_status_state, layer_status_update_cb,
                            layer_status_get_state)

ZMK_SUBSCRIPTION(widget_layer_status, zmk_layer_state_changed);

#else /* peripheral */

/*
 * Peripheral: layer state arrives via the status relay (status_relay.c).
 * Names come from this half's own copy of the keymap devicetree — the DT
 * is present even though keymap.c isn't compiled on peripherals. Indexed
 * by layer id (== DT child order), which is what the relay carries.
 * Studio runtime *renames* on the central won't propagate here (DT names
 * only); Studio layer edits still show the right layer id.
 */

#include "../peripheral_status_relay.h"

#define DT_DRV_COMPAT zmk_keymap
#define LAYER_NAME_ENTRY(node) DT_PROP_OR(node, display_name, DT_PROP_OR(node, label, "")),

static const char *layer_names[] = {DT_INST_FOREACH_CHILD(0, LAYER_NAME_ENTRY)};

struct layer_status_state {
    uint8_t layer_id;
    bool valid;
};

static void set_layer_symbol(lv_obj_t *label, struct layer_status_state state) {
    if (!state.valid || state.layer_id >= ARRAY_SIZE(layer_names) ||
        strlen(layer_names[state.layer_id]) == 0) {
        lv_label_set_text(label, "----");
    } else {
        lv_label_set_text(label, layer_names[state.layer_id]);
    }
}

static void layer_status_update_cb(struct layer_status_state state) {
    struct zmk_widget_layer_status *widget;
    SYS_SLIST_FOR_EACH_CONTAINER(&widgets, widget, node) { set_layer_symbol(widget->obj, state); }
}

static struct layer_status_state layer_status_get_state(const zmk_event_t *eh) {
    return (struct layer_status_state){
        .layer_id = peripheral_status_relay_layer_id(),
        .valid = peripheral_status_relay_valid(),
    };
}

ZMK_DISPLAY_WIDGET_LISTENER(widget_layer_status, struct layer_status_state, layer_status_update_cb,
                            layer_status_get_state)

ZMK_SUBSCRIPTION(widget_layer_status, zmk_peripheral_status_relay_changed);

#endif /* IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL) */

int zmk_widget_layer_status_init(struct zmk_widget_layer_status *widget, lv_obj_t *parent) {
    widget->obj = lv_label_create(parent);

    lv_obj_set_size(widget->obj, 64, 10);

    sys_slist_append(&widgets, &widget->node);

    widget_layer_status_init();
    return 0;
}

lv_obj_t *zmk_widget_layer_status_obj(struct zmk_widget_layer_status *widget) {
    return widget->obj;
}
