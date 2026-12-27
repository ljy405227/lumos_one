#include "app_tasks.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "app_config.h"
#include "serial_console.h"

esp_err_t app_tasks_start(void)
{
    // 接收任务常驻运行，无需传入启动参数，也无需保存任务句柄。
    BaseType_t result = xTaskCreate(serial_console_task, "console_task",
                                    APP_CONSOLE_TASK_STACK_SIZE, NULL,
                                    APP_CONSOLE_TASK_PRIORITY, NULL);
    return result == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
