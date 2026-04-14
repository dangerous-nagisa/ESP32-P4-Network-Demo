/*
 * SPDX-FileCopyrightText: 2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_check.h"
#include "app_tasks.h"
#include "app_tasks_network.h"
#include "freertos/task.h"

/* LVGL/显示功能已禁用 */
// #include "esp_lv_adapter.h"
// #include "lvgl.h"
// #include "bsp/esp-bsp.h"
// #include "bsp/display.h"
// #include "lvgl_adapter_init.h"

static const char *TAG = "main";

void start_task(void *pvParameters);

void app_main(void)
{
    xTaskCreate(start_task, "start_task", 8192, NULL, 5, NULL);

    vTaskDelete(NULL);
}

void start_task(void *pvParameters)
{
    /* 显示功能已禁用 */
    // bsp_display_cfg_t cfg = {
    //     .hw_cfg = {
    //         .hdmi_resolution = BSP_HDMI_RES_NONE,
    //         .dsi_bus = {
    //             .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    //         },
    //     },
    // };
    // lv_display_t *disp = lvgl_adapter_init(&cfg);
    // assert(disp != NULL && "Failed to init LVGL adapter");
    // bsp_display_backlight_on();
    // ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
    // lv_demo_music();
    // lv_demo_benchmark();
    // lv_demo_widgets();
    // esp_lv_adapter_unlock();

    ESP_LOGI(TAG, "Display disabled, starting network...");

    esp_err_t err = app_network_bringup_sta();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "WiFi STA bring-up failed: %s", esp_err_to_name(err));
        vTaskDelete(NULL);
        return;
    }

    app_tasks_create();

    vTaskDelete(NULL);
}
