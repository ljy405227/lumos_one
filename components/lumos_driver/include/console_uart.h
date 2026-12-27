#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

/**
 * @brief 启动时调用一次，按 board_config.h 中的参数初始化 UART1。
 * @return 成功返回 ESP_OK，此后可以收发数据。失败返回 UART 驱动的错误码。
 */
esp_err_t console_uart_init(void);

/**
 * @brief 串口就绪后，等待并读取一个字节。
 * @param[out] byte 接收字节的存放地址，仅返回 1 时写入的数据有效。
 * @param wait 等待上限，单位为 FreeRTOS tick，portMAX_DELAY 表示一直等待。
 * @return 读取成功返回 1，超时返回 0，驱动错误返回负数。
 */
int console_uart_read_byte(uint8_t *byte, TickType_t wait);

/**
 * @brief 串口就绪后，按 printf 格式向 UART1 发送文本。
 * @param fmt 格式字符串，换行由调用方指定。
 * @return 成功返回写入字节数，失败返回负数。格式化结果过长时整条丢弃。
 */
int console_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
