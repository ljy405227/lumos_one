#include "esp_err.h"
#include "esp_log.h"
#include "app_config.h"
#include "app_log.h"
#include "app_tasks.h"
#include "board_config.h"
#include "console_uart.h"
#include "light_driver.h"
#include "time_manager.h"
#include "tube_display.h"
#include "wifi_manager.h"

/** @brief 先启动本地功能，再启动 Wi-Fi 和 OneNET，保证收到云端命令时灯控已初始化。 */
void app_main(void)
{
    // 接收任务创建后就可能立即运行，必须先让 UART 驱动就绪。
    // 串口初始化或任务创建失败时终止启动，避免误报串口已就绪。
    ESP_ERROR_CHECK(console_uart_init());
    ESP_ERROR_CHECK(app_tasks_start());

    // 系统控制台显示实际配置，外接串口则给出可直接试发的命令。
    ESP_LOGI("lumos", "UART%d ready: TX=GPIO%d RX=GPIO%d %d 8N1",
             APP_CONSOLE_UART_NUM, APP_CONSOLE_PIN_TX, APP_CONSOLE_PIN_RX,
             APP_CONSOLE_BAUD_RATE);
    APP_LOG("Lumos ready. Send ping to test UART%d.", APP_CONSOLE_UART_NUM);
    console_printf("【串口】radar 查看雷达，radar on 连续查看，radar off 停止，help 查看帮助。\r\n");

    // 灯控独立于串口。即使灯控初始化失败，也保留接收任务供排查。
    esp_err_t err = light_driver_init(0);
    if (err != ESP_OK) {
        ESP_LOGE("lumos", "Light initialization failed: %s", esp_err_to_name(err));
    }

    // 先准备好显示和对时通知，再启动 Wi-Fi，避免错过第一次获取 IP 的事件。
    err = tube_display_init();
    if (err == ESP_OK) {
        err = time_manager_init();
    }
    if (err == ESP_OK) {
        err = app_clock_task_start();
    }
    if (err != ESP_OK) {
        APP_LOG("时钟启动失败，%s", esp_err_to_name(err));
    }

    // MQTT 和时钟都依赖联网，但彼此不必等待。联网失败也不影响本地功能。
    err = wifi_manager_start();
    if (err != ESP_OK) {
        APP_LOG("Wi-Fi 启动失败：%s", esp_err_to_name(err));
        return;
    }
    err = app_mqtt_task_start();
    if (err != ESP_OK) {
        APP_LOG("OneNET 任务启动失败，%s", esp_err_to_name(err));
    }
}
