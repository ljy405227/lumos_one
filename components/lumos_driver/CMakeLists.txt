idf_component_register(
    SRCS "console_uart.c" "light_driver.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_driver_uart esp_driver_gpio esp_driver_ledc
)
