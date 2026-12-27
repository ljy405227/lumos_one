#pragma once

#include "console_terminal.h"

// 应用日志和命令回包走同一个 UART1，ESP_LOGx 仍走系统控制台。
#define APP_LOG(fmt, ...) \
    console_printf("[%s:%d %s] " fmt "\r\n", __FILE_NAME__, __LINE__, __func__, ##__VA_ARGS__)
