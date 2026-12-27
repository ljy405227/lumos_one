idf_component_register(
    SRCS "console_uart.c" "radar_uart.c" "light_driver.c" "tube_display.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_driver_uart esp_driver_gpio esp_driver_ledc esp_driver_gptimer
)
