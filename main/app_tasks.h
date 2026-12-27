#pragma once

#include "esp_err.h"

/**
 * @brief 串口初始化成功后调用一次，创建 UART1 接收任务。
 * @return 创建成功返回 ESP_OK，内存不足返回 ESP_ERR_NO_MEM。
 */
esp_err_t app_tasks_start(void);

/**
 * @brief 数码管和时间管理器就绪后调用一次，创建时钟显示任务。
 * @return 创建成功返回 ESP_OK，内存不足返回 ESP_ERR_NO_MEM。
 */
esp_err_t app_clock_task_start(void);
