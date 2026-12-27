#pragma once

/**
 * @brief UART1 就绪后由 app_tasks_start 创建的串口任务，按行接收文本并回复。
 * @param arg 雷达查看请求队列句柄。雷达未启动时传入 NULL，其余串口功能照常使用。
 * @note 遇到驱动读取错误时记录系统日志并结束本任务。
 */
void serial_console_task(void *arg);
