#pragma once

#include <stdbool.h>

// 由串口任务发给雷达任务，控制本地显示，不改变后台采集或上报周期。
typedef enum {
    RADAR_SHOW_ONCE,
    RADAR_STREAM_ON,
    RADAR_STREAM_OFF,
} radar_request_t;

// 由雷达任务在处理完一批数据和超时后统一更新。未收到或已失效的字段为 -1。
typedef struct {
    bool online;
    int presence;      // 0 无人，1 有人
    int motion;        // 0 无，1 静止，2 活跃
    int distance_cm;   // 厘米
    int motion_level;  // 体动幅度，0～100
    int breath_state;  // 1 正常，2 偏快，3 偏慢，4 无
    int breath_rate;   // 次/分钟
    int heart_rate;    // 次/分钟
    int bed_state;     // 0 离床，1 在床，2 无
    int sleep_state;   // 0 深睡，1 浅睡，2 清醒，3 无
} radar_snapshot_t;

/**
 * @brief 任务上下文读取最近一次雷达快照，无需等待串口，采集任务未启动时也可调用。
 * @return 同一轮采集的读数副本。online 为 false 时应忽略其余字段。
 */
radar_snapshot_t radar_get_snapshot(void);

/**
 * @brief UART2 初始化成功后运行的常驻任务，配置雷达、接收读数并处理 UART1 查看请求。
 * @param arg 非空的 FreeRTOS 队列句柄，队列元素类型为 radar_request_t。
 */
void radar_task(void *arg);
