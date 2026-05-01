/*
 * SPDX-FileCopyrightText: 2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include "esp_log.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "app_tasks_network.h"

static const char *TAG = "main";

void app_main(void)
{
    ESP_LOGI(TAG, "Starting ESP32-P4 network demo...");

    esp_err_t err = app_network_bringup_sta();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "WiFi STA bring-up failed: %s", esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "WiFi connected successfully!");

    /* 网络已就绪，可以在此添加应用逻辑 */
    for (;;)
    {
        vTaskDelay(pdMS_TO_TICKS(10000));
        ESP_LOGI(TAG, "Network alive, heap free=%lu",
                 (unsigned long)esp_get_free_heap_size());
    }
}
