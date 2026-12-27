#pragma once

#include "esp_err.h"

// 在串口初始化成功后调用一次。任务创建成功返回 ESP_OK，内存不足返回 ESP_ERR_NO_MEM。
esp_err_t app_tasks_start(void);
