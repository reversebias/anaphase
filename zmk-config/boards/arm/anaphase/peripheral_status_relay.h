/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <zmk/event_manager.h>

// Raised on the peripheral when the central relays fresh status.
struct zmk_peripheral_status_relay_changed {
    uint8_t layer_id;
    uint8_t profile_index;
};

ZMK_EVENT_DECLARE(zmk_peripheral_status_relay_changed);

// Last relayed state; valid is false until the first relay arrives after boot.
bool peripheral_status_relay_valid(void);
uint8_t peripheral_status_relay_layer_id(void);
uint8_t peripheral_status_relay_profile_index(void);
