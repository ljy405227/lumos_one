#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

// 按 board_config.h 安装并配置串口。启动时调用一次，返回 ESP_OK 后才能收发。
esp_err_t console_uart_init(void);

// 读取一个字节写入 *byte。wait 以 FreeRTOS tick 为单位，portMAX_DELAY 表示一直等待。
// 返回 1 时 *byte 有效，0 表示超时，负数表示驱动错误。
int console_uart_read_byte(uint8_t *byte, TickType_t wait);

// 按 printf 格式发送，换行由调用方指定。返回写入字节数，失败返回负数。
// 格式化结果超出缓冲区时整条丢弃，避免对端收到不完整的回包。
int console_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
