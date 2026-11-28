/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 And137. Modified RecoveryGateway (fork of Mattboxx/RecoveryGateway). */
/* ESP32-P4: old ESP32-C6 co-processor firmware (factory ESP-Hosted that
 * reports 0.0.0) does not answer some Wi-Fi requests; each one then blocks the
 * caller for the ESP-Hosted RPC timeout (5 s). The first such timeout at boot
 * (setting the station beacon timeout) marks the C6 as legacy. From then on:
 *  - requests known to be missing on it are skipped at once;
 *  - any other listed request that times out is skipped until restart.
 * With current C6 firmware nothing is skipped and errors are not remembered.
 * On other targets these are no-ops. */
#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "sdkconfig.h"

typedef enum {
    COPROC_INACTIVE_TIME,   /* esp_wifi_set/get_inactive_time (missing on legacy) */
    COPROC_MAX_TX_POWER,    /* esp_wifi_get_max_tx_power */
    COPROC_STA_AID,         /* esp_wifi_ap_get_sta_aid */
    COPROC_POWER_SAVE,      /* esp_wifi_set_ps / esp_wifi_get_ps */
    COPROC_FW_VERSION,      /* esp_hosted_get_coprocessor_fwversion (missing on legacy) */
    COPROC_FEATURE_COUNT
} coproc_feature_t;

#if CONFIG_IDF_TARGET_ESP32P4
/* true: do not send this request to the C6. */
bool coproc_skip(coproc_feature_t f);
/* Report the result of a request that was sent. */
void coproc_result(coproc_feature_t f, esp_err_t err);
/* true once the C6 is known to run legacy firmware. */
bool coproc_legacy(void);
#else
static inline bool coproc_skip(coproc_feature_t f) { (void)f; return false; }
static inline void coproc_result(coproc_feature_t f, esp_err_t err) { (void)f; (void)err; }
static inline bool coproc_legacy(void) { return false; }
#endif
