# SPDX-License-Identifier: MIT

# Suppresses duplicate unit-address warnings at build time for power, clock,
# acl and flash-controller on the nRF52840 (same as upstream ZMK boards).
list(APPEND EXTRA_DTC_FLAGS "-Wno-unique_unit_address_if_enabled")
