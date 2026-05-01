idf_component_register(
    SRCS
        "main.c"
        "app_tasks_network.c"
    INCLUDE_DIRS "."
    REQUIRES
        esp_wifi
        esp_netif
        lwip
        esp_event
        nvs_flash
        espressif__esp_wifi_remote
)
