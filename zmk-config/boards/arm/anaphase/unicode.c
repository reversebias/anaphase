/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: MIT
 *
 * &uni CODEPOINT - profile-aware unicode entry (central-only; the keymap
 * runs on the central). Reads the active profile's OS from profile_os.h at
 * press time and types that OS's raw-codepoint incantation:
 *
 *   LINUX   ctrl+shift+u, 4 hex digits, Enter        (IBus)
 *   MACOS   hold option, 4 hex digits, release       ("Unicode Hex Input"
 *                                                      source must be active)
 *   WINDOWS hold alt, numpad-+, hex digits, release  (EnableHexNumpad=1
 *                                                      registry key)
 *   other / USB endpoint: no-op (BIOS-safe)
 *
 * Emission is a step sequencer on a delayable work item - one press or
 * release per tick, UNI_STEP_MS apart - because IMEs need inter-key spacing
 * and blocking a work queue with sleeps is rude. One sequence in flight at
 * a time; presses while busy are dropped (log). Codepoints are BMP-only
 * (4 hex digits, all current symbols qualify); macOS would need UTF-16
 * surrogate pairs beyond that.
 *
 * Caveat: explicit modifiers held by the user during entry would
 * contaminate the sequence (symbol entry is a deliberate SYSTEM-layer act,
 * so this is not guarded against).
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#if IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)

#define DT_DRV_COMPAT anaphase_behavior_unicode

#include <zephyr/device.h>
#include <drivers/behavior.h>
#include <zmk/behavior.h>
#include <zmk/ble.h>
#include <zmk/endpoints.h>
#include <zmk/event_manager.h>
#include <zmk/events/keycode_state_changed.h>
#include <dt-bindings/zmk/keys.h>
#include "profile_os.h"

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

#define UNI_STEP_MS 10
#define UNI_MAX_STEPS 16

struct uni_step {
    uint32_t encoded;
    bool press;
};

static struct uni_step uni_seq[UNI_MAX_STEPS];
static int uni_len;
static int uni_idx;

static const uint32_t hex_key[16] = {N0, N1, N2, N3, N4, N5, N6, N7,
                                     N8, N9, A,  B,  C,  D,  E,  F};
// Windows EnableHexNumpad wants numpad digits; a-f stay letter keys.
static const uint32_t hex_key_kp[16] = {KP_N0, KP_N1, KP_N2, KP_N3, KP_N4, KP_N5,
                                        KP_N6, KP_N7, KP_N8, KP_N9, A,     B,
                                        C,     D,     E,     F};

static void push_tap(uint32_t encoded) {
    uni_seq[uni_len++] = (struct uni_step){encoded, true};
    uni_seq[uni_len++] = (struct uni_step){encoded, false};
}

static void push_hex(uint32_t codepoint, const uint32_t *keys) {
    for (int shift = 12; shift >= 0; shift -= 4) {
        push_tap(keys[(codepoint >> shift) & 0xF]);
    }
}

static void uni_work_cb(struct k_work *work) {
    if (uni_idx < uni_len) {
        struct uni_step *st = &uni_seq[uni_idx++];
        raise_zmk_keycode_state_changed_from_encoded(st->encoded, st->press, k_uptime_get());
        k_work_reschedule(k_work_delayable_from_work(work), K_MSEC(UNI_STEP_MS));
    } else {
        uni_len = 0;
    }
}

static K_WORK_DELAYABLE_DEFINE(uni_work, uni_work_cb);

static int uni_binding_pressed(struct zmk_behavior_binding *binding,
                               struct zmk_behavior_binding_event event) {
    uint32_t cp = binding->param1;

    if (uni_len != 0) {
        LOG_WRN("unicode sequence busy, dropping U+%04X", cp);
        return ZMK_BEHAVIOR_OPAQUE;
    }
    if (cp > 0xFFFF) {
        LOG_ERR("U+%X outside BMP, unsupported", cp);
        return ZMK_BEHAVIOR_OPAQUE;
    }

    enum anaphase_host_os os = HOST_OS_NONE;
    if (zmk_endpoints_selected().transport == ZMK_TRANSPORT_BLE) {
        int idx = zmk_ble_active_profile_index();
        if (idx >= 0 && idx < ANAPHASE_PROFILE_COUNT) {
            os = anaphase_profile_os[idx];
        }
    }

    switch (os) {
    case HOST_OS_LINUX:
        push_tap(LC(LS(U)));
        push_hex(cp, hex_key);
        push_tap(RET);
        break;
    case HOST_OS_MACOS:
        uni_seq[uni_len++] = (struct uni_step){LALT, true};
        push_hex(cp, hex_key);
        uni_seq[uni_len++] = (struct uni_step){LALT, false};
        break;
    case HOST_OS_WINDOWS:
        uni_seq[uni_len++] = (struct uni_step){LALT, true};
        push_tap(KP_PLUS);
        push_hex(cp, hex_key_kp);
        uni_seq[uni_len++] = (struct uni_step){LALT, false};
        break;
    default:
        return ZMK_BEHAVIOR_OPAQUE; // android / USB / unknown: no-op
    }

    uni_idx = 0;
    k_work_reschedule(&uni_work, K_NO_WAIT);
    return ZMK_BEHAVIOR_OPAQUE;
}

static int uni_binding_released(struct zmk_behavior_binding *binding,
                                struct zmk_behavior_binding_event event) {
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api uni_driver_api = {
    .binding_pressed = uni_binding_pressed,
    .binding_released = uni_binding_released,
};

BEHAVIOR_DT_INST_DEFINE(0, NULL, NULL, NULL, NULL, POST_KERNEL,
                        CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &uni_driver_api);

#endif /* DT_HAS_COMPAT_STATUS_OKAY */

#endif /* IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL) */
