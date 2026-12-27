#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

/**
 * @brief 在启动时钟任务和 Wi-Fi 前调用一次，设置本地时区并创建校时通知。
 * @return 成功返回 ESP_OK，重复初始化返回 ESP_ERR_INVALID_STATE，内存不足返回 ESP_ERR_NO_MEM。
 */
esp_err_t time_manager_init(void);

/**
 * @brief 每次 Wi-Fi 获得 IP 时调用，首次启动 SNTP，重连时重新发起校时。
 * @return ESP_OK 表示请求已启动，实际校时结果由时钟任务接收。
 */
esp_err_t time_manager_request_sync(void);

/**
 * @brief 由时钟任务等待一次新的校时成功通知，调用前须完成初始化。
 * @param wait 等待上限，单位为 FreeRTOS tick，portMAX_DELAY 表示一直等待。
 * @return 收到通知返回 true，超时或尚未初始化返回 false。
 */
bool time_manager_wait_for_sync(TickType_t wait);
