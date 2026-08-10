# SPDX-License-Identifier: MIT

# UF2 output is now produced natively via CONFIG_BUILD_OUTPUT_UF2 (family ID
# and base address come from SOC_NRF52840_QIAA + the code_partition chosen),
# replacing the old hand-rolled uf2conv.py post-build hook.
# DC/DC setup moved from board.c to Kconfig (SOC_DCDC_NRF52X_HV).

target_sources_ifdef(CONFIG_ANAPHASE_STATUS_RELAY app PRIVATE status_relay.c)
target_sources_ifdef(CONFIG_ANAPHASE_MACOS_MODE app PRIVATE mac_mode.c)
target_sources_ifdef(CONFIG_ANAPHASE_UNICODE app PRIVATE unicode.c)

if(CONFIG_ZMK_DISPLAY)
  target_sources_ifdef(CONFIG_CUSTOM_WIDGET_BATTERY_STATUS app PRIVATE widgets/battery_status.c)
  target_sources_ifdef(CONFIG_CUSTOM_WIDGET_OUTPUT_STATUS app PRIVATE widgets/output_status.c)
  target_sources_ifdef(CONFIG_CUSTOM_WIDGET_LAYER_STATUS app PRIVATE widgets/layer_status.c)
endif()

zephyr_library()
zephyr_library_include_directories(${ZEPHYR_LVGL_MODULE_DIR})
zephyr_library_sources_ifdef(CONFIG_ZMK_DISPLAY custom_status_screen.c)
zephyr_library_sources(${ZEPHYR_BASE}/misc/empty_file.c)
zephyr_library_include_directories(${CMAKE_SOURCE_DIR}/include)
