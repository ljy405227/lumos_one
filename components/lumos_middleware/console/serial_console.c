#include "serial_console.h"

#include <stdbool.h>
#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "console_uart.h"
#include "middleware_config.h"

/** @brief 处理一行有效文本，收到 ping 时回复 pong，其余内容加上 echo 前缀后回显。 */
static void handle_line(const char *line)
{
    if (strcmp(line, "ping") == 0) {
        console_printf("pong\r\n");
    } else {
        console_printf("echo: %s\r\n", line);
    }
}

/** @brief 逐字节接收 UART1 数据，在换行或空闲超时时处理整行，并报告输入错误。 */
void serial_console_task(void *arg)
{
    char line[APP_CONSOLE_LINE_LENGTH];
    size_t length = 0;
    // 只记录本行的第一个错误，在行结束时统一回复一次。
    const char *error = NULL;

    while (true) {
        // 空闲时一直等待。收到数据后，每个字节都会重新开始计算空闲时间。
        // 若首字节非法，length 仍为 0，也要靠超时结束该行并清除错误。
        TickType_t wait = (length || error) ? pdMS_TO_TICKS(APP_CONSOLE_IDLE_MS) : portMAX_DELAY;
        uint8_t byte;
        int received = console_uart_read_byte(&byte, wait);
        if (received < 0) {
            // 串口本身已报错，改用系统日志报告并停止任务，避免反复读失败占用 CPU。
            ESP_LOGE("console", "UART read failed");
            vTaskDelete(NULL);
            return;
        }

        // 超时和换行都结束当前行。遇到 CRLF 时，CR 已清空状态，后续 LF 作为空行忽略。
        if (received == 0 || byte == '\r' || byte == '\n') {
            if (error) {
                console_printf("error: %s\r\n", error);
            } else if (length > 0) {
                line[length] = '\0';
                handle_line(line);
            }
            length = 0;
            error = NULL;
            continue;
        }

        // 出错后丢弃到行尾，避免把后半段当成下一条命令。
        if (error) {
            continue;
        }
        // 留一个字节给 '\0'。刚好填满有效区仍可正常换行，再来一个数据字节才超长。
        if (length == sizeof(line) - 1) {
            error = "line too long";
        } else if (byte < ' ' || byte == 0x7f) {
            // 拒绝其余 ASCII 控制字符，尤其是会让 strcmp 提前结束的内嵌 '\0'。
            error = "invalid character";
        } else {
            line[length++] = (char)byte;
        }
    }
}
