#include "app_tasks.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "app_config.h"
#include "clock_display.h"
#include "serial_console.h"

/** @brief 创建 UART1 接收任务，让串口在其他模块初始化期间就能响应输入。 */
esp_err_t app_tasks_start(void)
{
    // 接收任务常驻运行，无需传入启动参数，也无需保存任务句柄。
    BaseType_t result = xTaskCreate(serial_console_task, "console_task",
                                    APP_CONSOLE_TASK_STACK_SIZE, NULL,
                                    APP_CONSOLE_TASK_PRIORITY, NULL);
    return result == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

/** @brief 创建时钟显示任务，由它等待首次对时并按秒更新数码管。 */
esp_err_t app_clock_task_start(void)
{
    // 显示任务与串口任务分开启动，时钟初始化失败时仍能通过串口排查。
    BaseType_t result = xTaskCreate(clock_display_task, "clock_display",
                                    APP_CLOCK_TASK_STACK_SIZE, NULL,
                                    APP_CLOCK_TASK_PRIORITY, NULL);
    return result == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
