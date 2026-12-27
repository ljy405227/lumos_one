idf_component_register(
    SRCS "console/serial_console.c" "net/wifi_manager.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES lumos_driver nvs_flash esp_netif esp_event esp_wifi esp_timer
)
