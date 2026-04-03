idf_component_register(
    SRCS 
        "main.c"
        "lvgl_adapter_init.c"
        "app_tasks.c"
        "app_tasks_network.c"
    INCLUDE_DIRS "."
    REQUIRES
        lvgl__lvgl
        espressif__esp_lvgl_adapter
        espressif__esp_lcd_ek79007      # LCD 驱动
        esp_wifi
        esp_netif
        lwip
        esp_event
        nvs_flash
        espressif__esp_wifi_remote
        mqtt                            # ESP-MQTT 客户端
        esp_timer
        bsp_extra                       # 本地 BSP（提供部分头文件）
)

# LVGL 头文件定义
idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
target_compile_definitions(${lvgl_lib} PRIVATE LV_LVGL_H_INCLUDE_SIMPLE)
