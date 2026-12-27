#pragma once

#include "esp_err.h"

/**
 * @brief console_terminal_init 成功后调用一次，启动 UART2 雷达采集和 UART1 控制台。
 * @return 控制台创建成功返回 ESP_OK，内存不足返回 ESP_ERR_NO_MEM。雷达启动失败单独提示。
 */
esp_err_t app_tasks_start(void);

/**
 * @brief 数码管和时间管理器就绪后调用一次，创建时钟显示任务。
 * @return 创建成功返回 ESP_OK，内存不足返回 ESP_ERR_NO_MEM。
 */
esp_err_t app_clock_task_start(void);

/**
 * @brief 初始化灯控并启动 Wi-Fi 后调用一次，创建等待联网的 OneNET 任务。
 * @return 任务创建成功返回 ESP_OK，内存不足返回 ESP_ERR_NO_MEM。
 */
esp_err_t app_mqtt_task_start(void);
