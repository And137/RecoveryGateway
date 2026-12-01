if(NOT CMAKE_BUILD_EARLY_EXPANSION AND NOT CONFIG_LWIP_IP4_REASSEMBLY)
    message(FATAL_ERROR "Enable CONFIG_LWIP_IP4_REASSEMBLY for safe TCP/UDP receive DNAT; regenerate old sdkconfig files before building.")
endif()

# Generate index_html_data.c by gzipping main/index.html at configure
# time. We can't use EMBED_TXTFILES / target_add_binary_data because
# PIO's SCons wrapper double-prefixes the .S output path, breaking the
# assembly step. A helper Python script (gen_index_html_gz.py) does the
# gzip + hex-array emission — Python ships with PIO's toolchain so we
# lose no cross-platform support.
#
# Written under main/ rather than ${CMAKE_CURRENT_BINARY_DIR} because
# the latter is empty during PIO's first configure pass and ends up
# dropping the file in the project root. The generated file is in
# .gitignore.
#
# Tell CMake to re-run the helper whenever index.html OR the helper
# itself changes — without this the device would keep serving a stale
# SPA blob.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             "${CMAKE_CURRENT_LIST_DIR}/index.html"
             "${CMAKE_CURRENT_LIST_DIR}/gen_index_html_gz.py")
# UI translations are injected by the helper; any dictionary change must
# regenerate the embedded page as well.
file(GLOB _i18n_files "${CMAKE_CURRENT_LIST_DIR}/i18n/*.json")
if(_i18n_files)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_i18n_files})
endif()
# 3.0: one image with every Web UI language (the 3.5 MB app slots of the 8 MB
# layout have room). The 2.1 migration bridge must fit a 1920 KiB 2.x slot and
# stays English only.
if(CONFIG_TSR_MIGRATION_BRIDGE)
    set(_index_flags "--english-only")
    set(_index_c "index_html_data_en.c")
else()
    set(_index_flags "")
    set(_index_c "index_html_data.c")
endif()
find_package(Python3 REQUIRED)
execute_process(
    COMMAND ${Python3_EXECUTABLE}
            "${CMAKE_CURRENT_LIST_DIR}/gen_index_html_gz.py" ${_index_flags}
            "${CMAKE_CURRENT_LIST_DIR}/index.html"
            "${CMAKE_CURRENT_LIST_DIR}/${_index_c}"
    RESULT_VARIABLE _gz_rc
    OUTPUT_VARIABLE _gz_out
    ERROR_VARIABLE  _gz_err)
if(NOT _gz_rc EQUAL 0)
    message(FATAL_ERROR
            "gen_index_html_gz.py failed (rc=${_gz_rc}):\n${_gz_out}${_gz_err}")
endif()
message(STATUS "index.html: ${_gz_out}")

# Per-board "<name>.local" (lan_name.c): lwIP's own mDNS responder from the
# pinned SDK, compiled here; ESP-IDF builds only its separate mdns component.
# lwip_mdns/mdns.c is the SDK file with patches for netif teardown and probing on an
# uplink without IPv6 addresses); the two other files are used as shipped.
set(_lwip_mdns "${IDF_PATH}/components/lwip/lwip/src/apps/mdns")

# Optional modules (see Kconfig.projbuild): off in the 3.0 images.
set(_tsr_optional "")
if(CONFIG_TSR_SNMP)
    list(APPEND _tsr_optional "snmp_ops.c")
endif()
if(CONFIG_TSR_DDNS)
    list(APPEND _tsr_optional "ddns.c")
endif()
# And137 fork: BLE bridge for a Meshtastic nRF52 node (env esp32-s3-ble).
set(_tsr_ble_reqs "")
if(CONFIG_TSR_BLE_MESH_BRIDGE)
    list(APPEND _tsr_optional "ble_bridge.c")
    list(APPEND _tsr_ble_reqs bt esp_coex)
endif()
# And137 fork: target-specific sources and dependencies. The ESP32-P4 has no
# radio of its own; its Wi-Fi runs on an ESP32-C6 over SDIO (ESP-Hosted), and
# esp_wifi_remote provides the esp_wifi API on top of it.
set(_tsr_target_srcs "")
set(_tsr_target_reqs "")
if(IDF_TARGET STREQUAL "esp32s3")
    list(APPEND _tsr_target_srcs "fast_chksum_xtensa.S")
endif()
if(IDF_TARGET STREQUAL "esp32p4")
    list(APPEND _tsr_target_reqs espressif__esp_wifi_remote espressif__esp_hosted)
endif()
idf_component_register(SRCS "main.c" ${_tsr_optional}
                            "ap_policy.c"
                            "log_capture.c"
                            "nvs_params.c"
                            "tailscale_manager.c"
                            "tailscale_mtu.c"
                            "lwip_route_hook.c"
                            "web_ui.c"
                            "web_port.c"
                            "web_idle.c"
                            "web_transfer.c"
                            "peer_dns.c"
                            "netif_hooks.c"
                            "wifi_networks.c"
                            "wifi_power_save.c"
                            "wol.c"
                            "homelab_ops.c"
                            "health_monitor.c"
                            "homelab_ops_http.c"
                            "config_profiles.c"
                            "service_check.c"
                            "eth_uplink.c"
                            "cell_uplink.c"
                            "cell_quota.c"
                            "ap_traffic.c"
                            "cell_hilink.c"
                            "usb_port.c"
                            "layout_migration.c"
                            "storage_store.c"
                            "history.c"
                            "nvs_flags.c"
                            "settings_snapshot.c"
                            "tailnet_names.c"
                            "notify_channels.c"
                            "telegram_commands.c"
                            "boot_timeline.c"
                            "notify_text.c"
                            "throughput.c"
                            "service_lease.c"
                            "service_transfer.c"
                            "mqtt_integration.c"
                            "runtime_metrics.c"
                            "fourvia6.c"
                            "ntfy_integration.c"
                            "ntfy_json_stream.c"
                            "dhcp_reservations.c"
                            "portmap.c"
                            "forwarding_config.c"
                            "tailnet_forward.c"
                            "mesh_relay.c"
                            "coproc_compat.c"
                            "tailnet_input.c"
                            "perf_hooks.c"
                            "fast_chksum.c"
                            ${_tsr_target_srcs}
                            "tailnet_reassembly.c"
                            "mac_deny.c"
                            "reset_history.c"
                            "ota.c"
                            "ota_remote.c"
                            "ota_flash.c"
                            "first_boot.c"
                            "first_boot_core.c"
                            "lan_name.c"
                            "lwip_mdns/mdns.c"
                            "${_lwip_mdns}/mdns_domain.c"
                            "${_lwip_mdns}/mdns_out.c"
                            "${_index_c}"
                    PRIV_REQUIRES esp_wifi nvs_flash esp_event esp_netif esp_timer
                                  lwip microlink wpa_supplicant
                                  esp-tls mbedtls
                                  esp_http_server espressif__cjson esp_app_format
                                  acl sdlog remote_console console
                                  web_password net_diag dhcpserver
                                  espcoredump dns_relay snmp_agent cli task_reaper
                                  app_update spi_flash esp_partition esp_psram
                                  espressif__mqtt espressif__w5500
                                  espressif__usb
                                  esp_http_client
                                  esp_eth esp_driver_spi esp_driver_gpio esp_driver_uart
                                  esp_driver_tsens esp_ringbuf
                                  ${_tsr_target_reqs}
                                  ${_tsr_ble_reqs}
                    INCLUDE_DIRS "."
                    LDFRAGMENTS "freertos_queue_iram.lf" "usb_flash.lf")

# Phase 1.9k: wrap ip_napt_forward to skip NAPT for tailnet CGNAT
# (100.64/10) destinations. Otherwise NAPT rewrites the AP-client
# source IP to the WG netif's CGNAT address and breaks the TCP
# 4-tuple at the tailnet peer.
# Native ESP-IDF refreshes the same header before compilation. PlatformIO
# performs the refresh in its pre-build hook, independently of its CMake cache.
get_filename_component(_mtg_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(_mtg_identity_tool "${_mtg_root}/tools/build_identity.py")
set(_mtg_identity_header "${CMAKE_BINARY_DIR}/mtg_build_identity.h")
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${_mtg_identity_tool}" "${_mtg_root}" "${_mtg_identity_header}"
    RESULT_VARIABLE _mtg_identity_result)
if(NOT _mtg_identity_result EQUAL 0)
    message(FATAL_ERROR "Could not write the firmware identity header")
endif()
add_custom_target(mtg_refresh_build_identity
    COMMAND "${Python3_EXECUTABLE}" "${_mtg_identity_tool}" "${_mtg_root}" "${_mtg_identity_header}"
    BYPRODUCTS "${_mtg_identity_header}"
    VERBATIM)
add_dependencies(${COMPONENT_LIB} mtg_refresh_build_identity)
target_include_directories(${COMPONENT_LIB} PRIVATE "${CMAKE_BINARY_DIR}")

# Address changes are announced from the GOT_IP handler (lan_name_uplink_up).
target_compile_definitions(${COMPONENT_LIB} PRIVATE LWIP_MDNS_RESPONDER=1 MDNS_RESP_USENETIF_EXTCALLBACK=0)

target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=ip_napt_forward")
# Pull the policy entry point out of the static archive even when lwIP is
# scanned after main and its only reference is rewritten by the linker.
target_link_libraries(${COMPONENT_LIB} INTERFACE
    "-Wl,--wrap=ip4_input"
    "-Wl,--undefined=__wrap_ip4_input")

# Phase 1.9l: wrap ip4_route_src_hook to add CGNAT-→-WG routing and
# the exit-node LAN-bypass + self-traffic fallback on top of the
# ESP-IDF default. The default symbol lives in
# components/lwip/port/hooks/lwip_default_hooks.c.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=ip4_route_src_hook")
# IPv4 UDP/TCP checksum through the Xtensa loop (main/fast_chksum.c); its
# wrapper also carries the -prof checksum counter.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=ip_chksum_pseudo")

# Test-only TCP/IP task counters (main/perf_hooks.c), -prof images only.
if("$ENV{TSR_PERF_PROFILE}" STREQUAL "1")
    foreach(_ph_sym IN ITEMS udp_sendto inet_chksum esp_wifi_internal_tx_by_ref)
        target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${_ph_sym}")
    endforeach()
endif()

# Capture the IDF panic-handler output into the RTC pre-crash ring.
# Wrap BOTH panic_print_str AND panic_print_char so we catch the calls
# from external objects (panic_handler.c / panic_arch.c / eh_frame_parser.c
# use panic_print_str; panic_print_hex/dec use panic_print_char). The
# linker's --wrap only intercepts undefined references between objects,
# so the intra-object panic_print_str → panic_print_char calls inside
# panic.c stay unwrapped and don't double-count.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=panic_print_char")
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=panic_print_str")
# panic_print_hex/dec call panic_print_char intra-object inside panic.c,
# which --wrap cannot intercept. Wrap them too so the Backtrace's hex
# addresses and the register-dump decimals actually appear in the ring.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=panic_print_hex")
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=panic_print_dec")
