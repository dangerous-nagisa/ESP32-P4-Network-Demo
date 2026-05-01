#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "esp_err.h"

/**
 * @brief Initialize WiFi STA and block until connected.
 *
 * Uses ESP-Hosted (SDIO) to connect to external WiFi chip.
 * Returns only after connected with IP, or on failure/timeout.
 */
esp_err_t app_network_bringup_sta(void);

#ifdef __cplusplus
}
#endif
