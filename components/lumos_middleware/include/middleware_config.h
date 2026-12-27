#pragma once

#define APP_CONSOLE_LINE_LENGTH  96    // 含字符串结束符
#define APP_CONSOLE_IDLE_MS      1000  // 收到部分内容后，无新字节也按行结束

// 雷达采集和串口显示各自计时，关闭连续显示不影响采集。
#define APP_RADAR_QUERY_MS       5000   // 主动查询是否有人
#define APP_RADAR_OFFLINE_MS     15000  // 连续未收到有效读数时判定掉线
#define APP_RADAR_DISPLAY_MS     3000   // UART1 连续查看间隔

// 从一次连接失败或断开开始计时，单位为毫秒。
#define APP_WIFI_RETRY_INTERVAL_MS  5000

// 旧安卓 App 每秒读取一次属性。断线期间不积压历史测量值。
#define APP_MQTT_REPORT_MS  1000
#define APP_MQTT_RETRY_MS   5000

// POSIX 时区偏移的符号与 UTC 偏移相反。CST-8 表示北京时间（UTC+8），无夏令时。
#define APP_TIMEZONE             "CST-8"
#define APP_NTP_SERVER_NAME      "ntp.aliyun.com"
