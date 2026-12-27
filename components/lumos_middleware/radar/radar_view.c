#include "radar_view.h"

#include <stdio.h>
#include "console_terminal.h"

#define VALUE_SIZE  32  // 容纳十进制数字、UTF-8 单位和字符串结束符

/** @brief 给有效读数加上单位，缺失时单独提示等待，避免出现“等待数据 次/分钟”。 */
static const char *format_value(char buffer[VALUE_SIZE], int value, const char *unit)
{
    if (value == RADAR_UNKNOWN) {
        return "等待数据";
    }
    snprintf(buffer, VALUE_SIZE, "%d%s", value, unit);
    return buffer;
}

/** @brief 将模块状态码翻译成中文，将五行作为一次串口写入，避免其他任务的日志插入其中。 */
void radar_print_readings(const int values[R60_FIELD_COUNT])
{
    if (values[R60_PRESENCE] == 0) {
        console_printf("\r\n【雷达】在线\r\n"
                       "【人体】无人\r\n"
                       "【呼吸】—\r\n"
                       "【心率】—\r\n"
                       "【睡眠】—\r\n");
        return;
    }

    // 协议层已检查状态码范围。未收到状态时不能直接用 -1 作为数组下标。
    static const char *const motion[] = {"无运动信息", "静止", "活跃"};
    static const char *const breath[] = {"", "正常，", "偏快，", "偏慢，", "暂无读数"};
    static const char *const bed[] = {"离床", "在床", "无入床信息"};
    static const char *const sleep[] = {"深睡", "浅睡", "清醒", "暂无睡眠阶段"};
    const char *presence = values[R60_PRESENCE] == 1 ? "有人" : "等待确认是否有人";
    int motion_state = values[R60_MOTION];
    int breathing = values[R60_BREATH_STATE];
    int in_bed = values[R60_BED];
    int stage = values[R60_SLEEP];

    char distance[VALUE_SIZE], level[VALUE_SIZE], rate[VALUE_SIZE], heart[VALUE_SIZE];
    char person[160];
    if (motion_state == RADAR_UNKNOWN && values[R60_DISTANCE_CM] == RADAR_UNKNOWN &&
        values[R60_MOVEMENT] == RADAR_UNKNOWN) {
        // 刚收到第一帧时合并相同提示，不在一行里重复三次“等待数据”。
        snprintf(person, sizeof(person), "%s", values[R60_PRESENCE] == 1
                 ? "有人，动作、距离和体动等待数据" : "等待数据");
    } else {
        snprintf(person, sizeof(person), "%s，%s，距离 %s，体动 %s", presence,
                 motion_state == RADAR_UNKNOWN ? "动作待确认" : motion[motion_state],
                 format_value(distance, values[R60_DISTANCE_CM], " 厘米"),
                 format_value(level, values[R60_MOVEMENT], "/100"));
    }
    const char *breath_rate = format_value(rate, values[R60_BREATH_RATE], " 次/分钟");
    // 离床或实时探测模式下没有睡眠阶段。呼吸状态“无”时同样不展示上次的频率。
    const char *stage_text = "";
    if (in_bed == 1) {
        stage_text = stage == RADAR_UNKNOWN ? "等待数据" : sleep[stage];
    }
    console_printf("\r\n【雷达】在线\r\n"
                   "【人体】%s\r\n"
                   "【呼吸】%s%s\r\n"
                   "【心率】%s\r\n"
                   "【睡眠】%s%s%s\r\n",
                   person,
                   breathing == RADAR_UNKNOWN ? "" : breath[breathing],
                   breathing == 4 ? "" : breath_rate,
                   format_value(heart, values[R60_HEART_RATE], " 次/分钟"),
                   in_bed == RADAR_UNKNOWN ? "等待数据" : bed[in_bed],
                   in_bed == 1 ? "，" : "", stage_text);
}
