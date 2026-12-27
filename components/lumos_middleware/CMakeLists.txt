idf_component_register(
    SRCS
        "console/serial_console.c"
        "console/console_terminal.c"
        "net/wifi_manager.c"
        "net/onenet_mqtt.c"
        "net/onenet_model.c"
        "net/time_manager.c"
        "clock/clock_display.c"
        "radar/r60abd1.c"
        "radar/radar_manager.c"
        "radar/radar_view.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES lumos_driver nvs_flash esp_netif esp_event esp_wifi esp_timer mqtt json
)
