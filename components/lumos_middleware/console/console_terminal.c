#include "console_terminal.h"

#include <stdbool.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "console_uart.h"
#include "middleware_config.h"

#define PROMPT          "> "
#define CLEAR_LINE      "\r\x1b[2K"
#define PERCENT_COLUMN  "\x1b[26G"  // 从第 26 列起给百分比数字留三格
#define INPUT_VIEW_SIZE 72          // 80 列终端中，给提示符和省略标记留出空间

// 互斥范围涵盖“清输入行、写日志、还原输入行”整个过程。等待按键时不占用此锁。
static SemaphoreHandle_t s_lock;
static char s_input[APP_CONSOLE_LINE_LENGTH];
static size_t s_length;
static int s_last_brightness = -1;  // -1 表示上一条已完成的输出不能再被调光覆盖

/** @brief 将一段终端文本完整交给 UART1，空字符串无需调用驱动。 */
static bool write_text(const char *text)
{
    size_t size = strlen(text);
    return size == 0 || console_uart_write(text, size) == (int)size;
}

/** @brief 在当前行重画提示符和输入末尾，长命令编辑时避免折行侵占上一条日志。 */
static bool draw_input(void)
{
    if (s_length <= INPUT_VIEW_SIZE) {
        return write_text(PROMPT) && write_text(s_input);
    }

    // 按字节截取显示窗口时跳过 UTF-8 续字节，提交时仍会显示完整命令。
    size_t start = s_length - INPUT_VIEW_SIZE;
    while (((uint8_t)s_input[start] & 0xc0) == 0x80) {
        ++start;
    }
    return write_text(PROMPT "...") && write_text(s_input + start);
}

/** @brief 在持锁状态下把整条日志放到输入行上方，随后恢复未提交的命令。 */
static bool print_above_input(const char *text)
{
    s_last_brightness = -1;
    return write_text(CLEAR_LINE) && write_text(text) && draw_input();
}

/** @brief 初始化 UART1 及共享的终端显示状态，确保各任务首次打印前就能串行访问。 */
esp_err_t console_terminal_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = console_uart_init();
    if (err != ESP_OK) {
        vSemaphoreDelete(s_lock);
        s_lock = NULL;
        return err;
    }
    return write_text(PROMPT) ? ESP_OK : ESP_FAIL;
}

/** @brief 格式化并打印一条普通消息，任何普通输出都会结束本次连续调光显示。 */
int console_printf(const char *fmt, ...)
{
    // 共用缓冲区由终端锁保护，避免给 Wi-Fi 等回调所在的任务额外分配大块栈空间。
    static char buffer[APP_CONSOLE_TX_BUF_SIZE];
    xSemaphoreTake(s_lock, portMAX_DELAY);
    va_list args;
    va_start(args, fmt);
    int length = vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    if (length < 0 || (size_t)length >= sizeof(buffer) || !print_above_input(buffer)) {
        length = -1;
    }
    xSemaphoreGive(s_lock);
    return length;
}

/** @brief 首次显示完整调光日志，后续只改上一行的三格数字，并恢复输入光标。 */
void console_show_brightness(int percent)
{
    if (percent < 0 || percent > 100) {
        return;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    char text[96];
    if (s_last_brightness < 0) {
        // 首次输出和后续更新使用同一列定位，不以中文的 UTF-8 字节数推算列宽。
        snprintf(text, sizeof(text), "【OneNET】灯带亮度已设为" PERCENT_COLUMN "%3d%%。\r\n", percent);
        if (print_above_input(text)) {
            s_last_brightness = percent;
        }
    } else if (s_last_brightness != percent) {
        // ESC 7 保存输入光标，上移一行写入固定宽度数字，ESC 8 恢复光标。
        // 这里没有换行符，100% 降到 5% 时前两格会被空格擦掉。
        snprintf(text, sizeof(text), "\x1b" "7\x1b[1A" PERCENT_COLUMN "%3d\x1b" "8", percent);
        s_last_brightness = write_text(text) ? percent : -1;
    }
    xSemaphoreGive(s_lock);
}

/** @brief 同步当前输入内容，普通按键只发送新增字符，退格或窗口滚动时重画一行。 */
void console_update_input(const char *line, size_t length)
{
    if (length >= sizeof(s_input)) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    size_t previous = s_length;
    bool appended = length > previous && length <= INPUT_VIEW_SIZE &&
                    memcmp(s_input, line, previous) == 0;
    memcpy(s_input, line, length);
    s_input[length] = '\0';
    s_length = length;
    if (appended) {
        write_text(s_input + previous);
    } else {
        write_text(CLEAR_LINE);
        draw_input();
    }
    xSemaphoreGive(s_lock);
}

/** @brief 将输入行留在终端历史中，下一次调光必须另起一行。 */
void console_submit_input(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_length > INPUT_VIEW_SIZE) {
        write_text(CLEAR_LINE PROMPT);
        write_text(s_input);
    }
    s_input[0] = '\0';
    s_length = 0;
    s_last_brightness = -1;
    write_text("\r\n" PROMPT);
    xSemaphoreGive(s_lock);
}
