/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: MIT
 *
 * macOS mode. Two central-only pieces (the keymap runs on the central, so
 * neither is needed on the peripheral):
 *
 * 1. Mode driver: activates the M_BASE layer when the active endpoint is a
 *    BLE profile designated as a mac (ANAPHASE_MAC_PROFILES). USB is always
 *    PC mode (BIOS use). The M-SHIFT/M-FUNC/M-FNSHFT overlays follow via
 *    conditional_layers in the keymap.
 *
 * 2. mac_swap behavior (TAB cell on M_BASE via mm_tab_mac): Windows-style
 *    hold-and-cycle app switching. First TAB press with phys-ALT held
 *    registers RIGHT cmd (right so the LEFT-cmd-keyed arrow/tab morphs stay
 *    dormant during the switcher, and so iTerm2's Left-Cmd->Ctrl remap is
 *    unaffected) and masks ALT for a clean switcher; cmd is held until
 *    phys-ALT releases. TAB press/release pass through normally, so holding
 *    TAB autorepeats in the switcher.
 *
 *    Self-heal: this is a hand-rolled press/release pairing - exactly the
 *    code shape that causes stuck modifiers when buggy - so a watchdog
 *    force-ends the session after 5s without a TAB press. Worst case is the
 *    switcher committing early, never a stuck cmd.
 *
 *    Known cosmetic limitation: mod-morph masking is a global set/clear, so
 *    a morph firing mid-session (e.g. CTRL+TAB inside the switcher) clears
 *    the ALT mask on its release; the switcher then sees option held, which
 *    macOS tolerates.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#if IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)

#include <zephyr/device.h>
#include <drivers/behavior.h>
#include <zmk/behavior.h>
#include <zmk/hid.h>
#include <zmk/keymap.h>
#include <zmk/ble.h>
#include <zmk/endpoints.h>
#include <zmk/event_manager.h>
#include <zmk/events/ble_active_profile_changed.h>
#include <zmk/events/endpoint_changed.h>
#include <zmk/events/keycode_state_changed.h>
#include <dt-bindings/zmk/keys.h>

/* ------------------------------------------------------------------ */
/* Mode driver                                                          */
/* ------------------------------------------------------------------ */

// Which BLE profile indices are macs. Index order matches the OLED nickname
// table in widgets/output_status.c: 0 HOME PC, 1 MISC PC, 2 WORK MAC,
// 3 MISC MAC, 4 ANDROID. Names are cosmetic; these indices are the truth.
#define ANAPHASE_MAC_PROFILES (BIT(2) | BIT(3))

// Layer id of M_BASE - must match the keymap's layer order (second child).
#define M_BASE_LAYER_ID 1

static void mac_mode_update(void) {
    bool mac = false;

    if (zmk_endpoints_selected().transport == ZMK_TRANSPORT_BLE) {
        mac = (BIT(zmk_ble_active_profile_index()) & ANAPHASE_MAC_PROFILES) != 0;
    }

    if (mac == zmk_keymap_layer_active(M_BASE_LAYER_ID)) {
        return;
    }

    LOG_INF("mac mode %s", mac ? "on" : "off");
    if (mac) {
        zmk_keymap_layer_activate(M_BASE_LAYER_ID);
    } else {
        zmk_keymap_layer_deactivate(M_BASE_LAYER_ID);
    }
}

static int mac_mode_listener(const zmk_event_t *eh) {
    mac_mode_update();
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(mac_mode, mac_mode_listener);
ZMK_SUBSCRIPTION(mac_mode, zmk_ble_active_profile_changed);
ZMK_SUBSCRIPTION(mac_mode, zmk_endpoint_changed);

static int mac_mode_init(void) {
    mac_mode_update();
    return 0;
}

SYS_INIT(mac_mode_init, APPLICATION, 99);

/* ------------------------------------------------------------------ */
/* mac_swap behavior                                                    */
/* ------------------------------------------------------------------ */

#define DT_DRV_COMPAT anaphase_behavior_mac_tab_swapper

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

#define SWAP_HEAL_TIMEOUT K_SECONDS(5)

static bool swapping;
static bool tab_down;

static void end_swap_session(void) {
    if (!swapping) {
        return;
    }
    swapping = false;
    if (tab_down) {
        // Commit ordering: drop TAB before cmd so a still-held TAB can't
        // type into the newly focused app.
        raise_zmk_keycode_state_changed_from_encoded(TAB, false, k_uptime_get());
        tab_down = false;
    }
    raise_zmk_keycode_state_changed_from_encoded(RGUI, false, k_uptime_get());
    zmk_hid_masked_modifiers_clear();
}

static void swap_heal_cb(struct k_work *work) { end_swap_session(); }
static K_WORK_DELAYABLE_DEFINE(swap_heal_work, swap_heal_cb);

static int swap_keycode_listener(const zmk_event_t *eh) {
    if (swapping) {
        const struct zmk_keycode_state_changed *ev = as_zmk_keycode_state_changed(eh);
        if (ev != NULL && !ev->state && ev->usage_page == HID_USAGE_KEY &&
            ev->keycode == HID_USAGE_KEY_KEYBOARD_LEFTALT) {
            k_work_cancel_delayable(&swap_heal_work);
            end_swap_session();
        }
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(mac_swap_kc, swap_keycode_listener);
ZMK_SUBSCRIPTION(mac_swap_kc, zmk_keycode_state_changed);

static int swap_binding_pressed(struct zmk_behavior_binding *binding,
                                struct zmk_behavior_binding_event event) {
    if (!swapping && (zmk_hid_get_explicit_mods() & MOD_LALT)) {
        swapping = true;
        zmk_hid_masked_modifiers_set(MOD_LALT);
        raise_zmk_keycode_state_changed_from_encoded(RGUI, true, event.timestamp);
    }

    if (swapping) {
        k_work_reschedule(&swap_heal_work, SWAP_HEAL_TIMEOUT);
    }

    tab_down = true;
    raise_zmk_keycode_state_changed_from_encoded(TAB, true, event.timestamp);
    return ZMK_BEHAVIOR_OPAQUE;
}

static int swap_binding_released(struct zmk_behavior_binding *binding,
                                 struct zmk_behavior_binding_event event) {
    if (tab_down) {
        tab_down = false;
        raise_zmk_keycode_state_changed_from_encoded(TAB, false, event.timestamp);
    }
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api mac_swap_driver_api = {
    .binding_pressed = swap_binding_pressed,
    .binding_released = swap_binding_released,
};

BEHAVIOR_DT_INST_DEFINE(0, NULL, NULL, NULL, NULL, POST_KERNEL,
                        CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &mac_swap_driver_api);

#endif /* DT_HAS_COMPAT_STATUS_OKAY */

#endif /* IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL) */
