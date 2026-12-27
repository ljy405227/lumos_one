#pragma once

/**
 * @brief 启动数码管和时间管理器后创建的时钟任务。首次对时前保持熄屏，之后按秒更新。
 * @param arg 未使用，创建任务时传入 NULL。
 */
void clock_display_task(void *arg);
