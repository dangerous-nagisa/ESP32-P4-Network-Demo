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
        espressif__esp_lcd_ek79007
        esp_driver_ledc
        esp_wifi
        esp_netif
        lwip
        esp_event
        nvs_flash
        espressif__esp_wifi_remote
        espressif__esp32_p4_function_ev_board_noglib   # ← 新增：官方 EV 板 BSP
        bsp_extra                                      # ← 新增：你本地的 bsp_extra
)

# LVGL 头文件定义
idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
target_compile_definitions(${lvgl_lib} PRIVATE LV_LVGL_H_INCLUDE_SIMPLE)
