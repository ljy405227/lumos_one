#pragma once

#include <stddef.h>
#include "esp_err.h"

/**
 * @brief 在启动任何输出任务前调用一次，初始化 UART1 和交互式终端，显示输入提示符。
 * @return 成功返回 ESP_OK，失败返回内存不足、串口初始化或写入错误。
 */
esp_err_t console_terminal_init(void);

/**
 * @brief 终端就绪后在任务中打印普通日志或命令回包，保留用户正在输入的内容。
 * @param fmt printf 格式的完整消息，可含多行，末尾应有 CRLF。
 * @return 成功返回正文的字节数，不含终端控制序列。格式化失败、过长或发送失败返回 -1。
 */
int console_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/**
 * @brief 调光成功后在任务中显示亮度，连续调用只更新上一条成功日志的数值。
 * @param percent 驱动已写入的亮度，单位为百分比，范围 0～100。
 */
void console_show_brightness(int percent);

/**
 * @brief 由 UART1 接收任务在输入或退格后调用，更新尚未提交的输入行。
 * @param line 当前可显示的完整 UTF-8 文本，不能含终端控制字符。
 * @param length 文本字节数，不含结束符，最多 APP_CONSOLE_LINE_LENGTH - 1 字节。
 */
void console_update_input(const char *line, size_t length);

/** @brief 由 UART1 接收任务在提交非空行或错误行时调用，保留输入历史并开始新行。 */
void console_submit_input(void);
