#pragma once

// ESP-IDF 的任务栈大小以字节为单位。
#define APP_CONSOLE_TASK_STACK_SIZE  3072
#define APP_CONSOLE_TASK_PRIORITY    5

#define APP_CLOCK_TASK_STACK_SIZE    3072
#define APP_CLOCK_TASK_PRIORITY      4

#define APP_RADAR_TASK_STACK_SIZE    4096
#define APP_RADAR_TASK_PRIORITY      4
#define APP_RADAR_QUEUE_LENGTH       8     // 最多暂存 8 条串口查看请求

#define APP_MQTT_TASK_STACK_SIZE     5120  // OneNET 消息处理与周期上报，单位为字节
#define APP_MQTT_TASK_PRIORITY       4
