#include "serial_console.h"

#include <stdbool.h>
#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "console_terminal.h"
#include "console_uart.h"
#include "middleware_config.h"
#include "radar_manager.h"

typedef struct {
    char text[APP_CONSOLE_LINE_LENGTH];
    size_t length;       // 已接收的字节数，含尚未收齐的 UTF-8 字符
    size_t remaining;    // 当前字符还需要的续字节数，收齐后才显示
    const char *error;   // 每行仅记录第一个错误，提交时统一提示
} input_line_t;

/** @brief 将查看请求交给雷达任务，不在 UART1 接收循环中等待雷达应答。 */
static void send_radar_request(QueueHandle_t requests, radar_request_t request)
{
    if (!requests) {
        console_printf("【雷达】采集任务未启动，请检查启动日志。\r\n");
    } else if (xQueueSend(requests, &request, 0) != pdPASS) {
        console_printf("【雷达】查看请求过多，请稍后重试。\r\n");
    }
}

/** @brief 识别串口测试、帮助和雷达命令，其余有效文本仍按原方式回显。 */
static void handle_line(const char *line, QueueHandle_t requests)
{
    if (strcmp(line, "ping") == 0) {
        console_printf("pong\r\n");
    } else if (strcmp(line, "help") == 0) {
        console_printf("【串口帮助】回车执行，退格删除上一个字符\r\n"
                       "  radar      查看一次当前读数\r\n"
                       "  radar on   每 %d 秒显示一次雷达读数\r\n"
                       "  radar off  停止连续显示，继续采集\r\n"
                       "  ping       测试串口，收到后回复 pong\r\n"
                       "  help       显示本说明，其他文本加 echo 前缀回显\r\n",
                       APP_RADAR_DISPLAY_MS / 1000);
    } else if (strcmp(line, "radar") == 0) {
        send_radar_request(requests, RADAR_SHOW_ONCE);
    } else if (strcmp(line, "radar on") == 0) {
        send_radar_request(requests, RADAR_STREAM_ON);
    } else if (strcmp(line, "radar off") == 0) {
        send_radar_request(requests, RADAR_STREAM_OFF);
    } else {
        console_printf("echo: %s\r\n", line);
    }
}

/** @brief 根据 UTF-8 首字节确定字符长度，排除控制字符、孤立续字节及非法首字节。 */
static size_t character_size(uint8_t first)
{
    if (first >= ' ' && first <= '~') {
        return 1;
    }
    if (first >= 0xc2 && first <= 0xdf) {
        return 2;
    }
    if (first >= 0xe0 && first <= 0xef) {
        return 3;
    }
    if (first >= 0xf0 && first <= 0xf4) {
        return 4;
    }
    return 0;
}

/** @brief 校验 UTF-8 续字节，排除控制字符、过长编码、代理码点和超出 Unicode 上限的编码。 */
static bool valid_continuation(uint8_t previous, uint8_t byte)
{
    if ((byte & 0xc0) != 0x80) {
        return false;
    }
    // 只有首字节后的第一个续字节有额外限制，后面的续字节都在 0x80～0xBF 内。
    switch (previous) {
    case 0xc2: return byte >= 0xa0;  // 不向终端转发 C1 控制字符
    case 0xe0: return byte >= 0xa0;
    case 0xed: return byte <= 0x9f;
    case 0xf0: return byte >= 0x90;
    case 0xf4: return byte <= 0x8f;
    default:   return true;
    }
}

/** @brief 处理 BS 和 DEL，向前跳过 UTF-8 续字节，保证一次退格删除整个字符。 */
static void backspace(input_line_t *line)
{
    if (line->length == 0) {
        return;
    }
    do {
        --line->length;
    } while (line->length > 0 && ((uint8_t)line->text[line->length] & 0xc0) == 0x80);
    line->remaining = 0;
    console_update_input(line->text, line->length);
}

/** @brief 接收一个普通输入字节，完整字符才交给终端，避免异步日志插入汉字中间。 */
static void append_byte(input_line_t *line, uint8_t byte)
{
    if (line->remaining == 0) {
        size_t width = character_size(byte);
        if (width == 0) {
            line->error = "invalid character";
            return;
        }
        // 为整个字符和结尾的 '\0' 预留空间，最多接收 95 字节。
        if (line->length + width >= sizeof(line->text)) {
            line->error = "line too long";
            return;
        }
        line->remaining = width;
    } else if (!valid_continuation((uint8_t)line->text[line->length - 1], byte)) {
        line->error = "invalid character";
        return;
    }
    line->text[line->length++] = (char)byte;
    if (--line->remaining == 0) {
        console_update_input(line->text, line->length);
    }
}

/** @brief 收到回车或换行后提交整行，空行忽略，错误行只提示一次且不执行命令。 */
static void submit_line(input_line_t *line, QueueHandle_t requests)
{
    if (!line->length && !line->error) {
        return;
    }
    // 先结束输入行并释放终端锁，再执行可能继续打印的命令。
    console_submit_input();
    if (line->error || line->remaining) {
        console_printf("error: %s\r\n", line->error ? line->error : "invalid character");
    } else {
        line->text[line->length] = '\0';
        handle_line(line->text, requests);
    }
    *line = (input_line_t){0};
}

/** @brief 等待 UART1 按键，实时回显和编辑输入，仅在收到 CR 或 LF 后执行命令。 */
void serial_console_task(void *arg)
{
    QueueHandle_t requests = arg;
    input_line_t line = {0};

    for (;;) {
        uint8_t byte;
        int received = console_uart_read_byte(&byte, portMAX_DELAY);
        if (received < 0) {
            // 串口本身已报错，改用系统日志报告并停止任务，避免反复读失败占用 CPU。
            ESP_LOGE("console", "UART read failed");
            vTaskDelete(NULL);
            return;
        }

        if (received == 0) {
            continue;
        }

        if (byte == '\r' || byte == '\n') {
            // CR 已提交并清空状态，紧随其后的 LF 会作为空行忽略。
            submit_line(&line, requests);
        } else if (line.error) {
            // 错误发生后丢弃到行尾，避免误执行后半段。
            continue;
        } else if (byte == '\b' || byte == 0x7f) {
            backspace(&line);
        } else {
            append_byte(&line, byte);
        }
    }
}
