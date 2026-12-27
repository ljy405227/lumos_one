#include "radar_manager.h"

#include <stdbool.h>
#include <string.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "console_terminal.h"
#include "middleware_config.h"
#include "r60abd1.h"
#include "radar_uart.h"
#include "radar_view.h"

#define COMMAND_GAP_MS    100   // 分开发送指令，间隔内仍可接收应答
#define FRAME_TIMEOUT_MS  200   // 半帧长时间收不齐时重新寻找帧头
#define SETUP_RETRY_MS    3000  // 未收到自检通知时，启动阶段补发一次配置
#define ARRAY_COUNT(a)    (sizeof(a) / sizeof((a)[0]))

typedef enum {
    LINK_WAITING,  // 上电或雷达自检完成后，等待第一项读数
    LINK_ONLINE,
    LINK_OFFLINE,
} link_state_t;

// 所有状态只由 radar_task 访问。时间均取自单调时钟，不受网络对时调整影响。
typedef struct {
    link_state_t link;
    int values[R60_FIELD_COUNT];
    int64_t updated_ms[R60_FIELD_COUNT];
    int64_t last_data_ms;
    size_t setup_index;
    size_t query_index;
    int64_t retry_setup_ms;
    int64_t next_command_ms;
    int64_t next_presence_ms;
    bool streaming;
    int64_t next_display_ms;
} radar_state_t;

// 其他任务只读副本。临界区内不做串口读写、格式化或网络操作。
static portMUX_TYPE s_snapshot_lock = portMUX_INITIALIZER_UNLOCKED;
static radar_snapshot_t s_snapshot;

/** @brief 将已处理过期数据的状态复制到共享快照，避免跨任务读到半次更新。 */
static void update_snapshot(const radar_state_t *state)
{
    const int *values = state->values;
    radar_snapshot_t current = {
        .online = state->link == LINK_ONLINE,
        .presence = values[R60_PRESENCE],
        .motion = values[R60_MOTION],
        .distance_cm = values[R60_DISTANCE_CM],
        .motion_level = values[R60_MOVEMENT],
        .breath_state = values[R60_BREATH_STATE],
        .breath_rate = values[R60_BREATH_RATE],
        .heart_rate = values[R60_HEART_RATE],
        .bed_state = values[R60_BED],
        .sleep_state = values[R60_SLEEP],
    };
    portENTER_CRITICAL(&s_snapshot_lock);
    s_snapshot = current;
    portEXIT_CRITICAL(&s_snapshot_lock);
}

/** @brief 返回最近一份完整的雷达数据，让联网任务在临界区外独立组包。 */
radar_snapshot_t radar_get_snapshot(void)
{
    portENTER_CRITICAL(&s_snapshot_lock);
    radar_snapshot_t current = s_snapshot;
    portEXIT_CRITICAL(&s_snapshot_lock);
    return current;
}

typedef struct {
    uint8_t control;
    uint8_t command;
    uint8_t value;
} radar_command_t;

static const radar_command_t s_setup[] = {
    {0x80, 0x00, 0x01},  // 打开人体检测
    {0x81, 0x00, 0x01},  // 打开呼吸监测
    {0x85, 0x00, 0x01},  // 打开心率监测
    {0x84, 0x00, 0x01},  // 打开睡眠监测
    {0x81, 0x0C, 0x00},  // 关闭呼吸波形
    {0x85, 0x0A, 0x00},  // 关闭心率波形
};

// 这些状态只在变化时或长时间间隔后上报，检测到有人时主动补读一次。
static const radar_command_t s_queries[] = {
    {0x80, 0x82, 0x0F},  // 静止或活跃
    {0x81, 0x81, 0x0F},  // 呼吸状态
    {0x84, 0x81, 0x0F},  // 在床状态
    {0x84, 0x82, 0x0F},  // 睡眠阶段
};

/** @brief 使全部读数失效，保证无人、重启或掉线后不会沿用上一次的测量。 */
static void clear_readings(radar_state_t *state)
{
    for (int i = 0; i < R60_FIELD_COUNT; ++i) {
        state->values[i] = RADAR_UNKNOWN;
    }
}

/** @brief 从第一条配置重新开始，保留用户选择的连续查看模式。 */
static void restart_setup(radar_state_t *state)
{
    state->setup_index = 0;
    state->query_index = 0;
    state->retry_setup_ms = 0;
    state->next_presence_ms = 0;
}

/** @brief 每次最多发送一条到期指令，配置完成后即使掉线也继续查询是否有人。 */
static void send_due_command(radar_state_t *state, int64_t now)
{
    // 某些模块和主控同时上电时可能错过第一轮设置。已收到自检完成通知则无需补发。
    if (state->retry_setup_ms && now >= state->retry_setup_ms) {
        state->retry_setup_ms = 0;
        state->setup_index = 0;
        state->query_index = 0;
    }
    if (now < state->next_command_ms) {
        return;
    }
    radar_command_t command;
    if (state->setup_index < ARRAY_COUNT(s_setup)) {
        command = s_setup[state->setup_index++];
    } else if (now >= state->next_presence_ms) {
        command = (radar_command_t){0x80, 0x81, 0x0F};
        state->next_presence_ms = now + APP_RADAR_QUERY_MS;
    } else if (state->values[R60_PRESENCE] == 1 && state->query_index < ARRAY_COUNT(s_queries)) {
        command = s_queries[state->query_index++];
    } else {
        return;
    }

    state->next_command_ms = now + COMMAND_GAP_MS;
    if (r60_send(command.control, command.command, command.value) != ESP_OK) {
        // 本机发送失败时重新排队并限速。远端没有响应则由收帧超时统一判断。
        restart_setup(state);
        state->next_command_ms = now + APP_RADAR_QUERY_MS;
    }
}

/** @brief 合并经过校验的读数，区分自检完成、通信恢复和人员离开。 */
static void apply_report(radar_state_t *state, const r60_report_t *report, int64_t now)
{
    r60_field_t field = report->field;
    if (field == R60_READY) {
        // 模块可能比主控晚启动，也可能被单独复位。自检完成仅触发配置，不代表已有读数。
        clear_readings(state);
        restart_setup(state);
        if (state->link == LINK_ONLINE) {
            state->link = LINK_WAITING;
        }
        return;
    }
    if (field >= R60_FIELD_COUNT) {
        return;
    }
    if (state->link == LINK_OFFLINE) {
        restart_setup(state);
        console_printf("【雷达】通信已恢复，正在重新配置。\r\n");
    }
    state->link = LINK_ONLINE;
    state->last_data_ms = now;

    if (field == R60_PRESENCE) {
        if (report->value == 0) {
            clear_readings(state);
        } else if (state->values[R60_PRESENCE] != 1) {
            state->query_index = 0;
        }
    } else if (state->values[R60_PRESENCE] == 0) {
        // 无人期间仍可能收到模块的周期数据，只用它确认通信，不留给下一位使用者。
        return;
    } else if (field == R60_BED && report->value != 1) {
        state->values[R60_SLEEP] = RADAR_UNKNOWN;
    } else if (field == R60_SLEEP &&
               (state->values[R60_BED] == 0 || state->values[R60_BED] == 2)) {
        // 离床后晚到的睡眠上报不能带入下一次入床。
        return;
    } else if (field == R60_BREATH_STATE && report->value == 4) {
        state->values[R60_BREATH_RATE] = RADAR_UNKNOWN;
    }
    state->values[field] = report->value;
    state->updated_ms[field] = now;
}

/** @brief 一次处理接收区中的所有完整帧，仅把最后未收齐的部分移到开头留给下次读取。 */
static void receive_reports(radar_state_t *state)
{
    static uint8_t buffer[2 * R60_MAX_FRAME];
    static size_t used;
    static int64_t last_byte_ms;
    int count = radar_uart_read(buffer + used, sizeof(buffer) - used, pdMS_TO_TICKS(20));
    if (count < 0) {
        // 驱动异常时也要给其他任务让出 CPU，外层仍处理查看请求和掉线计时。
        vTaskDelay(pdMS_TO_TICKS(20));
        return;
    }
    int64_t now = esp_timer_get_time() / 1000;
    if (count > 0) {
        used += count;
        last_byte_ms = now;
    }

    size_t offset = 0;
    while (offset < used) {
        r60_report_t report;
        size_t consumed = r60_parse(buffer + offset, used - offset, &report);
        if (consumed == 0) {
            if (now - last_byte_ms < FRAME_TIMEOUT_MS) {
                break;
            }
            // 错误长度可能吞进一帧完整数据，超时后逐字节重新寻找帧头。
            ++offset;
            continue;
        }
        apply_report(state, &report, now);
        offset += consumed;
    }
    if (offset > 0) {
        used -= offset;
        memmove(buffer, buffer + offset, used);
    }
}

/** @brief 判断通信超时并淘汰过期的周期读数，保留只在状态变化时上报的字段。 */
static void check_timeouts(radar_state_t *state, int64_t now)
{
    if (state->link != LINK_OFFLINE && now - state->last_data_ms >= APP_RADAR_OFFLINE_MS) {
        state->link = LINK_OFFLINE;
        clear_readings(state);
        console_printf("【雷达】已离线，%d 秒未收到有效数据。请检查供电、共地和 TX/RX 接线。\r\n",
                       APP_RADAR_OFFLINE_MS / 1000);
    }

    // 大多数周期读数允许连续缺失三个周期。睡眠阶段约十分钟才更新一次，保留两个周期。
    static const int timeout_ms[R60_FIELD_COUNT] = {
        [R60_PRESENCE] = APP_RADAR_OFFLINE_MS,
        [R60_MOVEMENT] = 3000,
        [R60_DISTANCE_CM] = 6000,
        [R60_BREATH_RATE] = 9000,
        [R60_HEART_RATE] = 9000,
        [R60_SLEEP] = 20 * 60 * 1000,
    };
    for (int i = 0; i < R60_FIELD_COUNT; ++i) {
        if (timeout_ms[i] && now - state->updated_ms[i] >= timeout_ms[i]) {
            state->values[i] = RADAR_UNKNOWN;
        }
    }
}

/** @brief 手动查询时区分等待、在线和离线，离线期间不反复自动打印提示。 */
static void show_current(const radar_state_t *state)
{
    if (state->link == LINK_ONLINE) {
        radar_print_readings(state->values);
    } else if (state->link == LINK_WAITING) {
        console_printf("【雷达】等待数据，尚未收到有效读数。\r\n");
    } else {
        console_printf("【雷达】离线，正在自动重试。\r\n");
    }
}

/** @brief 处理一次串口查看请求，不改变雷达本身的采集和上报设置。 */
static void handle_request(radar_state_t *state, radar_request_t request, int64_t now)
{
    switch (request) {
    case RADAR_SHOW_ONCE:
        show_current(state);
        break;
    case RADAR_STREAM_ON:
        state->streaming = true;
        state->next_display_ms = now + APP_RADAR_DISPLAY_MS;
        console_printf("【雷达】已开启连续查看，在线时每 %d 秒显示一次。\r\n",
                       APP_RADAR_DISPLAY_MS / 1000);
        break;
    case RADAR_STREAM_OFF:
        state->streaming = false;
        console_printf("【雷达】已停止连续显示，仍在采集。\r\n");
        break;
    }
}

/** @brief 在一个任务内调度配置、收帧、掉线检测和串口查看，不阻塞时钟或联网启动。 */
void radar_task(void *arg)
{
    QueueHandle_t requests = arg;
    radar_state_t state = {.link = LINK_WAITING, .last_data_ms = esp_timer_get_time() / 1000};
    state.retry_setup_ms = state.last_data_ms + SETUP_RETRY_MS;
    clear_readings(&state);

    for (;;) {
        bool was_online = state.link == LINK_ONLINE;
        receive_reports(&state);
        int64_t now = esp_timer_get_time() / 1000;
        check_timeouts(&state, now);
        update_snapshot(&state);
        send_due_command(&state, now);

        radar_request_t request;
        bool manual = false;
        if (xQueueReceive(requests, &request, 0) == pdPASS) {
            manual = request == RADAR_SHOW_ONCE;
            handle_request(&state, request, now);
        }
        // 首次收到数据和恢复通信时各自动展示一次，同批到达的字段一起显示。
        if (state.link == LINK_ONLINE &&
            (!was_online || (state.streaming && now >= state.next_display_ms))) {
            if (!manual) {
                show_current(&state);
            }
            state.next_display_ms = now + APP_RADAR_DISPLAY_MS;
        }
    }
}
