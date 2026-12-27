#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

/**
 * @brief 创建雷达任务前调用一次，按板级接线初始化 R60ABD1 的 UART2。
 * @return 成功返回 ESP_OK，失败返回 UART 驱动错误码。
 */
esp_err_t radar_uart_init(void);

/**
 * @brief 初始化成功但雷达任务创建失败时调用，释放 UART2 占用的缓冲区和中断。
 * @return 成功返回 ESP_OK，失败返回 UART 驱动错误码。
 */
esp_err_t radar_uart_deinit(void);

/**
 * @brief UART2 就绪后由雷达任务读取一批字节，一次读取可能包含半帧或多帧。
 * @param[out] buffer 接收缓冲区，至少能容纳 capacity 个字节。
 * @param capacity 最多读取的字节数。
 * @param wait 等待数据的时间，单位为 FreeRTOS tick。
 * @return 实际读取的字节数，超时无数据返回 0，驱动错误返回负数。
 */
int radar_uart_read(uint8_t *buffer, size_t capacity, TickType_t wait);

/**
 * @brief UART2 就绪后由雷达任务发送一帧二进制命令。
 * @param frame 已包含帧头、校验和及帧尾的命令缓冲区。
 * @param length 整帧长度，单位为字节。
 * @return 全部写入返回 ESP_OK，否则返回 ESP_FAIL。写入成功不代表雷达已经应答。
 */
esp_err_t radar_uart_write(const uint8_t *frame, size_t length);
