#include "r60abd1.h"

#include "radar_uart.h"

// R60ABD1 用户手册 V3.6 第 8 章。相同读数的查询回复比主动上报多置命令字的 bit7。
// 表中只登记本轮要显示的项目，开关应答、心跳包和波形均不会更新读数。
static const struct {
    uint8_t control;
    uint8_t command;
    uint8_t length;
    int min;
    int max;
} s_fields[R60_FIELD_COUNT] = {
    [R60_PRESENCE]     = {0x80, 0x01, 1,  0, 1},
    [R60_MOTION]       = {0x80, 0x02, 1,  0, 2},
    [R60_MOVEMENT]     = {0x80, 0x03, 1,  0, 100},
    [R60_DISTANCE_CM]  = {0x80, 0x04, 2,  0, 65535},
    [R60_BREATH_STATE] = {0x81, 0x01, 1,  1, 4},
    [R60_BREATH_RATE]  = {0x81, 0x02, 1,  0, 35},
    [R60_HEART_RATE]   = {0x85, 0x02, 1, 60, 120},
    [R60_BED]          = {0x84, 0x01, 1,  0, 2},
    [R60_SLEEP]        = {0x84, 0x02, 1,  0, 3},
};

/** @brief 按协议从帧头累加到最后一个数据字节，只保留和的低 8 位。 */
static uint8_t checksum(const uint8_t *bytes, size_t length)
{
    uint8_t sum = 0;
    for (size_t i = 0; i < length; ++i) {
        sum += bytes[i];
    }
    return sum;
}

/** @brief 组装单字节指令并填入校验和，通过 UART2 发给雷达。 */
esp_err_t r60_send(uint8_t control, uint8_t command, uint8_t value)
{
    uint8_t frame[] = {0x53, 0x59, control, command, 0x00, 0x01, value, 0, 0x54, 0x43};
    frame[7] = checksum(frame, 7);
    return radar_uart_write(frame, sizeof(frame));
}

/** @brief 按高字节在前的顺序读取帧内的长度或人体距离。 */
static uint16_t read_be16(const uint8_t *bytes)
{
    return ((uint16_t)bytes[0] << 8) | bytes[1];
}

/** @brief 从串口字节流中识别帧头、校验整帧，并按协议表提取一个有效字段。 */
size_t r60_parse(const uint8_t *bytes, size_t size, r60_report_t *report)
{
    report->field = R60_IGNORED;
    if (size == 0) {
        return 0;
    }
    // 坏帧只跳过一个字节，避免漏掉紧随噪声的帧头，例如 53 53 59。
    if (bytes[0] != 0x53 || (size >= 2 && bytes[1] != 0x59)) {
        return 1;
    }
    if (size < 6) {
        return 0;
    }

    size_t length = read_be16(&bytes[4]);
    if (length == 0 || length > R60_MAX_PAYLOAD) {
        return 1;
    }
    size_t total = 6 + length + 3;
    if (size < total) {
        return 0;
    }
    if (bytes[total - 2] != 0x54 || bytes[total - 1] != 0x43 ||
        bytes[total - 3] != checksum(bytes, total - 3)) {
        return 1;
    }

    uint8_t control = bytes[2];
    uint8_t command = bytes[3];
    if (control == 0x05 && command == 0x01 && length == 1 && bytes[6] == 0x0F) {
        report->field = R60_READY;
        return total;
    }
    for (int i = 0; i < R60_FIELD_COUNT; ++i) {
        if (control != s_fields[i].control || (command & 0x7F) != s_fields[i].command ||
            length != s_fields[i].length) {
            continue;
        }
        int value = length == 2 ? read_be16(&bytes[6]) : bytes[6];
        if (value >= s_fields[i].min && value <= s_fields[i].max) {
            report->field = (r60_field_t)i;
            report->value = value;
        }
        break;
    }
    return total;
}
