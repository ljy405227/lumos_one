#pragma once

#include "r60abd1.h"

// 协议中的 0 可能代表无人、深睡或体动为零，不能用 0 代替尚未收到的字段。
#define RADAR_UNKNOWN  (-1)

/**
 * @brief 雷达在线时由采集任务调用，将同一时刻的五行中文读数一次写入 UART1。
 * @param values 按 r60_field_t 排列的有效读数，距离单位为厘米，频率为次/分钟。
 *               尚未收到或已经过期的字段使用 RADAR_UNKNOWN。
 */
void radar_print_readings(const int values[R60_FIELD_COUNT]);
