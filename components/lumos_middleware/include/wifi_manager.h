#pragma once

#include "esp_err.h"

/**
 * @brief UART1 就绪后调用一次，启动 Wi-Fi STA，后台连接并通过 DHCP 获取 IPv4 地址。
 * @return ESP_OK 表示驱动已启动或未配置网络而跳过。实际联网结果由 UART1 异步报告。
 *         启动失败时返回配置、存储或网络组件的错误码。
 */
esp_err_t wifi_manager_start(void);
