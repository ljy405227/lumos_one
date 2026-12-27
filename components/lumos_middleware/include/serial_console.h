#pragma once

// UART1 的接收任务入口，arg 未使用。由 app_tasks_start 在驱动就绪后创建。
// 持续按行收发，遇到驱动读取错误时记录系统日志并结束本任务。
void serial_console_task(void *arg);
