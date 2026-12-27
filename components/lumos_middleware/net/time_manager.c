#include "time_manager.h"

#include <stdlib.h>
#include <sys/time.h>
#include <time.h>
#include "esp_netif_sntp.h"
#include "freertos/semphr.h"
#include "middleware_config.h"

static SemaphoreHandle_t s_sync_done;

/**
 * @brief SNTP 校时成功回调，在系统时钟更新后通知显示任务读取新时间。
 * @note 回调运行在网络线程中，日志打印和数码管刷新交给显示任务处理。
 */
static void on_time_synced(struct timeval *tv)
{
    (void)tv;
    xSemaphoreGive(s_sync_done);
}

/** @brief 设置系统本地时区，并创建从 SNTP 回调通知时钟任务的二值信号量。 */
esp_err_t time_manager_init(void)
{
    if (s_sync_done != NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    // 系统时间仍以 UTC 计数，localtime_r() 根据这里设置的时区转换为北京时间。
    if (setenv("TZ", APP_TIMEZONE, 1) != 0) {
        return ESP_ERR_NO_MEM;
    }
    tzset();
    s_sync_done = xSemaphoreCreateBinary();
    return s_sync_done != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

/** @brief 首次获取 IP 时初始化并启动 SNTP，重新联网时复用已有客户端发起校时。 */
esp_err_t time_manager_request_sync(void)
{
    // 仅由默认事件循环调用，确保不会并发初始化同一个 SNTP 客户端。
    static bool started;
    if (s_sync_done == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (started) {
        // 重连后重新发起对时，无需等待下一个小时校准周期。
        return esp_netif_sntp_start();
    }

    // 首次获得 IP 后再启动域名解析。超时重试和后续周期校准交给 lwIP。
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(APP_NTP_SERVER_NAME);
    config.wait_for_sync = false;  // 使用自己的回调通知，避免 IDF 再分配一份等待信号量。
    config.sync_cb = on_time_synced;
    esp_err_t err = esp_netif_sntp_init(&config);
    if (err == ESP_OK) {
        started = true;
    }
    return err;
}

/** @brief 在指定的等待时间内接收校时通知，让时钟任务区分校时成功和等待超时。 */
bool time_manager_wait_for_sync(TickType_t wait)
{
    return s_sync_done != NULL && xSemaphoreTake(s_sync_done, wait) == pdTRUE;
}
