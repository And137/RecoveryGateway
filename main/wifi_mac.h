/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 And137. Modified RecoveryGateway (fork of Mattboxx/RecoveryGateway). */
/* Wi-Fi MAC addresses used to name the gateway (setup SSID suffix, .local
 * name, MQTT device id). The ESP32-P4 has no radio and no Wi-Fi MAC in its
 * eFuse (esp_read_mac fails with "mac type is incorrect"); its Wi-Fi runs on
 * the ESP32-C6. There the names come from the P4's own base MAC instead:
 * stable across boots and available before the C6 answers. */
#pragma once
#include <string.h>
#include "esp_err.h"
#include "esp_mac.h"
#include "sdkconfig.h"

static inline esp_err_t tsr_wifi_mac(uint8_t mac[6], esp_mac_type_t type)
{
#if CONFIG_IDF_TARGET_ESP32P4
    uint8_t base[6];
    esp_err_t err = esp_efuse_mac_get_default(base);
    if (err != ESP_OK) return err;
    if (type == ESP_MAC_WIFI_SOFTAP) return esp_derive_local_mac(mac, base);
    memcpy(mac, base, sizeof base);
    return ESP_OK;
#else
    return esp_read_mac(mac, type);
#endif
}
