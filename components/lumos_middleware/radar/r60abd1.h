#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

// 仅供雷达任务使用。数据帧依次包含 6 字节头部、数据、1 字节校验和、2 字节帧尾。
#define R60_MAX_PAYLOAD  32
#define R60_MAX_FRAME    (6 + R60_MAX_PAYLOAD + 3)

typedef enum {
    R60_PRESENCE,
    R60_MOTION,
    R60_MOVEMENT,
    R60_DISTANCE_CM,
    R60_BREATH_STATE,
    R60_BREATH_RATE,
    R60_HEART_RATE,
    R60_BED,
    R60_SLEEP,
    R60_FIELD_COUNT,
    // 以下事件不占用读数数组，也不能当作一次测量。
    R60_READY,
    R60_IGNORED,
} r60_field_t;

typedef struct {
    r60_field_t field;
    int value;  // 距离为厘米，频率为次/分钟，体动为 0～100，其余为模块状态码
} r60_report_t;

/**
 * @brief UART2 就绪后发送一条带单字节参数的 R60ABD1 设置或查询指令。
 * @param control 功能控制字。
 * @param command 该功能下的命令字。
 * @param value 开关值或查询参数。
 * @return 写入完整命令返回 ESP_OK，否则返回 ESP_FAIL。
 */
esp_err_t r60_send(uint8_t control, uint8_t command, uint8_t value);

/**
 * @brief 从接收区开头解析一帧或跳过噪声，调用方保留尚未消费的字节。
 * @param bytes 接收区起始地址。
 * @param size 当前可用的字节数。
 * @param[out] report 解析结果，非目标数据或坏帧标为 R60_IGNORED。
 * @return 已消费的字节数。返回 0 表示需要继续收齐当前帧。
 */
size_t r60_parse(const uint8_t *bytes, size_t size, r60_report_t *report);
