/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: MIT
 *
 * Single source of truth for which OS lives behind each BLE profile index.
 * Consumed by mac_mode.c (modifier layers) and unicode.c (codepoint entry
 * sequences). The OLED nicknames in widgets/output_status.c must stay in
 * the same order - if a profile changes purpose, edit BOTH files.
 *
 * Index:      0        1        2       3       4       5       6      7
 * Name:       WINDOWS1 WINDOWS2 MACOS 1 MACOS 2 LINUX 1 LINUX 2 PHONE  TABLET
 */

#pragma once

enum anaphase_host_os {
    HOST_OS_NONE, // no unicode entry, PC modifiers (android, unknown)
    HOST_OS_WINDOWS,
    HOST_OS_LINUX,
    HOST_OS_MACOS,
};

#define ANAPHASE_PROFILE_COUNT 8

static const enum anaphase_host_os anaphase_profile_os[ANAPHASE_PROFILE_COUNT] = {
    HOST_OS_WINDOWS, HOST_OS_WINDOWS, HOST_OS_MACOS, HOST_OS_MACOS,
    HOST_OS_LINUX,   HOST_OS_LINUX,   HOST_OS_NONE,  HOST_OS_NONE,
};
