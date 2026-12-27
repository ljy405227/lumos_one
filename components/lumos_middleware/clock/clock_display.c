#include "clock_display.h"

#include <sys/time.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "app_log.h"
#include "time_manager.h"
#include "tube_display.h"

// bit0 是最左一位。用第二位的小数点分隔小时和分钟。
#define CLOCK_SEPARATOR_MASK  (1u << 1)

/** @brief 将本地时间拆成四位时分数字，按秒数的奇偶控制第二位小数点。 */
static esp_err_t show_time(const struct tm *local)
{
    // 分别取十位和个位，凌晨 0 点到 9 点也保留小时的前导零。
    const uint8_t digits[APP_TUBE_DIGIT_COUNT] = {
        local->tm_hour / 10, local->tm_hour % 10,
        local->tm_min / 10,  local->tm_min % 10,
    };
    uint8_t dp_mask = (local->tm_sec & 1) ? CLOCK_SEPARATOR_MASK : 0;
    return tube_display_show(digits, dp_mask);
}

/** @brief 等待首次网络校时，随后每到整秒或收到新的校时通知就刷新数码管。 */
void clock_display_task(void *arg)
{
    (void)arg;
    // 数码管初始化时已经熄屏。首次对时成功前阻塞，避免显示尚未校准的系统时间。
    TickType_t wait = portMAX_DELAY;
    for (;;) {
        bool just_synced = time_manager_wait_for_sync(wait);
        if (!just_synced && wait == portMAX_DELAY) {
            continue;
        }

        // 校准一次后，断网也继续读取系统时钟。新校时通知可以提前结束等待。
        struct timeval now;
        struct tm local;
        if (gettimeofday(&now, NULL) != 0 || localtime_r(&now.tv_sec, &local) == NULL) {
            wait = pdMS_TO_TICKS(1000);
            continue;
        }
        if (just_synced) {
            APP_LOG("SNTP 对时成功，北京时间 %04d-%02d-%02d %02d:%02d:%02d",
                    local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                    local.tm_hour, local.tm_min, local.tm_sec);
        }
        esp_err_t err = show_time(&local);
        if (err != ESP_OK) {
            APP_LOG("时钟显示失败，%s", esp_err_to_name(err));
            vTaskDelete(NULL);
            return;
        }

        // 每轮按系统时钟重新计算离下一整秒的时间，避免固定延时累积误差。
        // 多等一个 tick，防止不足一个 tick 的余量被向下取整为 0。
        wait = pdMS_TO_TICKS((1000000 - now.tv_usec) / 1000) + 1;
    }
}
