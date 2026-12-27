#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

/**
 * @brief 启动 Wi-Fi STA，后台连接并通过 DHCP 获取 IPv4 地址。
 * @note UART1 就绪后调用一次。需要网络校时时，应在启动 Wi-Fi 前初始化时间管理器。
 * @return ESP_OK 表示驱动已启动或未配置网络而跳过。实际联网结果由 UART1 异步报告。
 *         启动失败时返回配置、存储或网络组件的错误码。
 */
esp_err_t wifi_manager_start(void);

/**
 * @brief Wi-Fi 启动后由业务任务等待 STA 获得 IP。读取不会清除状态，可供多个任务使用。
 * @param wait 等待上限，单位为 FreeRTOS tick，0 表示立即检查，portMAX_DELAY 表示一直等待。
 * @return 已获取 IP 返回 true，超时或未启用 Wi-Fi 返回 false。
 */
bool wifi_manager_wait_for_ip(TickType_t wait);
