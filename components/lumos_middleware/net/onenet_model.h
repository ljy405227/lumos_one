#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "radar_manager.h"

// 同一套 OneJSON 结构分别用于属性设置和上报回执，由 MQTT 主题决定读取哪个字段。
typedef struct {
    char id[32];     // 保留请求原有的数字字符串，包括前导零
    int brightness;  // 单位为 %，-1 表示没有合法的调光指令
    int code;        // 云端属性上报结果，-1 表示缺少合法的状态码
} onenet_message_t;

/**
 * @brief 将雷达快照和已生效的亮度编码成一条 OneNET 物模型上报消息。
 * @param[out] buffer 输出缓冲区，必须可写。
 * @param capacity 缓冲区容量，单位为字节，含字符串结束符。
 * @param id 本次上报的消息序号。
 * @param radar 来自 radar_get_snapshot 的非空快照地址。
 * @param brightness 最近成功设置的亮度（%），-1 表示灯控未就绪，此时省略该属性。
 * @return 成功返回消息字节数，不含结束符。容量不足或编码失败返回 -1。
 */
int onenet_encode_report(char *buffer, size_t capacity, uint32_t id,
                         const radar_snapshot_t *radar, int brightness);

/**
 * @brief 解析已完整接收、以零结尾且不含内嵌零字节的 OneJSON 消息。
 * @param payload MQTT 任务提供的非空消息文本。
 * @param[out] message 输出结构，成功时按接收主题分别检查 brightness 或 code。
 * @return 消息含可用于应答的合法 id 时返回 true，报文或 id 损坏时返回 false。
 */
bool onenet_decode_message(const char *payload, onenet_message_t *message);
