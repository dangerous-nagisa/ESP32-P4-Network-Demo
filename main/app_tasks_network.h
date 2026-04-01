#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "esp_err.h"

/**
 * @brief Bring up WiFi STA and block until an IPv4 address is acquired.
 *
 * The function returns only after the station is connected and has an IP,
 * or when retries are exhausted / timeout is reached.
 */
esp_err_t app_network_bringup_sta(void);

/**
 * @brief Create network-related FreeRTOS worker tasks.
 */
void app_network_tasks_create(void);

#ifdef __cplusplus
}
#endif
