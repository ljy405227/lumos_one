#pragma once

#define APP_CONSOLE_LINE_LENGTH  96    // 含字符串结束符
#define APP_CONSOLE_IDLE_MS      1000  // 收到部分内容后，无新字节也按行结束

// 从一次连接失败或断开开始计时，单位为毫秒。
#define APP_WIFI_RETRY_INTERVAL_MS  5000
