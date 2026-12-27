#pragma once

/**
 * @brief 终端就绪后由 app_tasks_start 创建的串口任务，逐字回显，收到换行才提交。
 * @param arg 雷达查看请求队列句柄。雷达未启动时传入 NULL，其余串口功能照常使用。
 * @note 遇到驱动读取错误时记录系统日志并结束本任务。
 */
void serial_console_task(void *arg);
