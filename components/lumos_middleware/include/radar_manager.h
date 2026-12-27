#pragma once

// 由串口任务发给雷达任务。只有雷达任务读写测量数据，查看时无需跨任务复制或加锁。
typedef enum {
    RADAR_SHOW_ONCE,
    RADAR_STREAM_ON,
    RADAR_STREAM_OFF,
} radar_request_t;

/**
 * @brief UART2 初始化成功后运行的常驻任务，配置雷达、接收读数并处理 UART1 查看请求。
 * @param arg 非空的 FreeRTOS 队列句柄，队列元素类型为 radar_request_t。
 */
void radar_task(void *arg);
