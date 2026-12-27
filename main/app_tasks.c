#include "app_tasks.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "app_config.h"
#include "clock_display.h"
#include "console_terminal.h"
#include "onenet_mqtt.h"
#include "radar_manager.h"
#include "radar_uart.h"
#include "serial_console.h"

/** @brief 启动独立的雷达收发任务，成功后将查看请求队列交给串口任务。 */
static QueueHandle_t start_radar_task(void)
{
    QueueHandle_t requests = xQueueCreate(APP_RADAR_QUEUE_LENGTH, sizeof(radar_request_t));
    esp_err_t err = requests ? radar_uart_init() : ESP_ERR_NO_MEM;
    if (err == ESP_OK) {
        if (xTaskCreate(radar_task, "radar", APP_RADAR_TASK_STACK_SIZE, requests,
                        APP_RADAR_TASK_PRIORITY, NULL) == pdPASS) {
            return requests;
        }
        // 把驱动占用的内存还给后续的控制台、时钟和 Wi-Fi。
        radar_uart_deinit();
        err = ESP_ERR_NO_MEM;
    }

    // 启动失败时不给控制台留下无人处理的队列，其他功能仍可正常启动。
    if (requests) {
        vQueueDelete(requests);
    }
    console_printf("【雷达】启动失败，%s。其他功能继续运行。\r\n", esp_err_to_name(err));
    return NULL;
}

/** @brief 先准备雷达请求队列，再启动 UART1 控制台，无需等待雷达自检或返回数据。 */
esp_err_t app_tasks_start(void)
{
    QueueHandle_t requests = start_radar_task();
    BaseType_t result = xTaskCreate(serial_console_task, "console_task",
                                    APP_CONSOLE_TASK_STACK_SIZE, requests,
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

/** @brief 创建 OneNET 任务，联网等待和消息收发独立于串口、雷达及显示任务。 */
esp_err_t app_mqtt_task_start(void)
{
    BaseType_t result = xTaskCreate(onenet_mqtt_task, "onenet", APP_MQTT_TASK_STACK_SIZE,
                                    NULL, APP_MQTT_TASK_PRIORITY, NULL);
    return result == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
