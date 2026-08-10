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
 * 2. mac_swap behavior (bound directly to the TAB cell on M_BASE): owns ALL
 *    tab semantics and the modifier-mask lifecycle.
 *    - plain TAB alone
 *    - phys-CTRL (= left cmd) held: emits ctrl+tab, cmd masked (in-app tab
 *      cycling; discrete taps - browsers in strip order cycle correctly,
 *      Firefox needs its MRU ctrl-tab setting unticked)
 *    - phys-ALT held: Windows-style hold-and-cycle app switcher. Registers
 *      RIGHT cmd (so the LEFT-cmd-keyed morphs stay dormant and FUNC+arrows
 *      navigate the switcher; iTerm2's Left-Cmd->Ctrl remap unaffected);
 *      cmd held until phys-ALT releases.
 *
 *    ALT suppression history - two failed designs, do not regress:
 *    v1 wrapped this in a mod-morph; upstream mod-morph clears the GLOBAL
 *    modifier mask unconditionally on every release, un-masking ALT after
 *    the first tab. v2 owned the mask here, but every OTHER morph release
 *    (e.g. the FUNC+arrow morphs used to navigate the switcher) still
 *    cleared it. Both leaked option mid-session, so a habitual ESC tap sent
 *    cmd+option+esc = Force Quit. v3 (current): no mask at all - a synthetic
 *    LALT-release keycode is sent at session start (refcount 1->0, OS sees
 *    alt up for the whole session); the eventual physical release clamps at
 *    zero in hid.c with only a log line. Nothing shared left to clobber.
 *
 *    Self-heal: hand-rolled press/release pairing is exactly the code shape
 *    that causes stuck modifiers, so a watchdog force-ends the session after
 *    5s without a TAB press. Worst case is the switcher committing early,
 *    never a stuck cmd. The watchdog path re-presses ALT synthetically
 *    (phys-ALT is necessarily still down there), so post-heal TAB opens a
 *    fresh session rather than typing a stray tab. Residual: the brief LGUI mask around a ctrl+tab
 *    press can still be clobbered by a simultaneous morph release (sub-100ms
 *    window, wrong tab action at worst; tolerated).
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
static bool ctrl_tab; // current TAB press is the masked ctrl+tab variant

static void end_swap_session(bool alt_still_held) {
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

    if (alt_still_held) {
        // Watchdog-ended session with phys-ALT still down (had it been
        // released, the keycode listener would have ended the session
        // first): re-press ALT synthetically so ZMK's state matches the
        // finger again - the next TAB then opens a fresh session instead
        // of typing a stray tab into the committed app.
        raise_zmk_keycode_state_changed_from_encoded(LALT, true, k_uptime_get());
    }
}

static void swap_heal_cb(struct k_work *work) { end_swap_session(true); }
static K_WORK_DELAYABLE_DEFINE(swap_heal_work, swap_heal_cb);

static int swap_keycode_listener(const zmk_event_t *eh) {
    if (swapping) {
        const struct zmk_keycode_state_changed *ev = as_zmk_keycode_state_changed(eh);
        if (ev != NULL && !ev->state && ev->usage_page == HID_USAGE_KEY &&
            ev->keycode == HID_USAGE_KEY_KEYBOARD_LEFTALT) {
            k_work_cancel_delayable(&swap_heal_work);
            end_swap_session(false);
        }
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(mac_swap_kc, swap_keycode_listener);
ZMK_SUBSCRIPTION(mac_swap_kc, zmk_keycode_state_changed);

static int swap_binding_pressed(struct zmk_behavior_binding *binding,
                                struct zmk_behavior_binding_event event) {
    zmk_mod_flags_t mods = zmk_hid_get_explicit_mods();

    if (!swapping && (mods & MOD_LALT)) {
        // Synthetic ALT release BEFORE swapping is set, so our own keycode
        // listener (which ends sessions on LALT release) ignores it.
        raise_zmk_keycode_state_changed_from_encoded(LALT, false, event.timestamp);
        swapping = true;
        raise_zmk_keycode_state_changed_from_encoded(RGUI, true, event.timestamp);
    }

    if (swapping) {
        // Session wins over the ctrl+tab branch: cmd+tab continues cycling.
        k_work_reschedule(&swap_heal_work, SWAP_HEAL_TIMEOUT);
        tab_down = true;
        raise_zmk_keycode_state_changed_from_encoded(TAB, true, event.timestamp);
        return ZMK_BEHAVIOR_OPAQUE;
    }

    if (mods & MOD_LGUI) {
        // CTRL+TAB -> ctrl+tab: mask the cmd, emit tab with implicit ctrl.
        ctrl_tab = true;
        zmk_hid_masked_modifiers_set(MOD_LGUI);
        tab_down = true;
        raise_zmk_keycode_state_changed_from_encoded(LC(TAB), true, event.timestamp);
        return ZMK_BEHAVIOR_OPAQUE;
    }

    tab_down = true;
    raise_zmk_keycode_state_changed_from_encoded(TAB, true, event.timestamp);
    return ZMK_BEHAVIOR_OPAQUE;
}

static int swap_binding_released(struct zmk_behavior_binding *binding,
                                 struct zmk_behavior_binding_event event) {
    if (!tab_down) {
        return ZMK_BEHAVIOR_OPAQUE;
    }
    tab_down = false;

    if (ctrl_tab) {
        ctrl_tab = false;
        raise_zmk_keycode_state_changed_from_encoded(LC(TAB), false, event.timestamp);
        // We own the mask; ctrl_tab never coexists with a session, so a
        // full clear is correct here.
        zmk_hid_masked_modifiers_clear();
    } else {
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
