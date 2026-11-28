/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 And137. Modified RecoveryGateway (fork of Mattboxx/RecoveryGateway). */
/* See coproc_compat.h. */
#include "coproc_compat.h"

#if CONFIG_IDF_TARGET_ESP32P4
#include <stdatomic.h>
#include "esp_log.h"

static const char *TAG = "coproc";
static atomic_bool s_legacy;
static atomic_uint s_unsupported;   /* bit per coproc_feature_t */

/* Requests that the factory C6 firmware is known not to answer. */
#define LEGACY_MISSING ((1u << COPROC_INACTIVE_TIME) | (1u << COPROC_FW_VERSION))

static bool timed_out(esp_err_t err) { return err == ESP_FAIL || err == ESP_ERR_TIMEOUT; }

bool coproc_legacy(void) { return atomic_load(&s_legacy); }

bool coproc_skip(coproc_feature_t f)
{
    unsigned bit = 1u << f;
    if (atomic_load(&s_unsupported) & bit) return true;
    return atomic_load(&s_legacy) && (LEGACY_MISSING & bit);
}

void coproc_result(coproc_feature_t f, esp_err_t err)
{
    if (!timed_out(err)) return;
    if (f == COPROC_INACTIVE_TIME && !atomic_exchange(&s_legacy, true))
        ESP_LOGW(TAG, "old ESP32-C6 firmware: requests it does not answer are skipped "
                      "(update it in System > Firmware > Wi-Fi co-processor)");
    if (!atomic_load(&s_legacy)) return;   /* current firmware: a real error, retry later */
    unsigned bit = 1u << f;
    if (!(atomic_fetch_or(&s_unsupported, bit) & bit))
        ESP_LOGW(TAG, "request %d not answered by the ESP32-C6; skipped until restart", (int)f);
}
#endif
