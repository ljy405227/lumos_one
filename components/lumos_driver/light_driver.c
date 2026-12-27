#include "light_driver.h"

#include <stdbool.h>
#include <stdint.h>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_check.h"
#include "soc/soc_caps.h"
#include "board_config.h"

#define LIGHT_LEDC_MODE      LEDC_LOW_SPEED_MODE
#define LIGHT_LEDC_TIMER     LEDC_TIMER_0
#define LIGHT_LEDC_CHANNEL   LEDC_CHANNEL_0
#define LIGHT_PERIOD_TICKS   (1u << APP_LIGHT_PWM_DUTY_RES_BITS)

// ESP32-S3 在最高分辨率下无法写入整周期计数。保留余量，确保 100% 可持续输出高电平。
_Static_assert(APP_LIGHT_PWM_DUTY_RES_BITS < SOC_LEDC_TIMER_BIT_WIDTH,
               "Full duty requires a resolution below the LEDC hardware limit");

static const char *TAG = "light";
static bool s_initialized;

/** @brief 将亮度限制在 0～100% 内，换算成每个 PWM 周期的高电平计数。 */
static uint32_t brightness_to_duty(int percent)
{
    // 先限幅再转无符号数，避免负数被当成很大的占空比。
    if (percent <= 0) {
        return 0;
    }
    if (percent >= 100) {
        return LIGHT_PERIOD_TICKS;
    }

    // 加 50 后整除 100，相当于四舍五入到最近的计数。10 位时 30% 对应 307/1024。
    return ((uint32_t)percent * LIGHT_PERIOD_TICKS + 50u) / 100u;
}

/** @brief 配置 TB6612 的方向和 PWM 信号，再以指定的开机亮度使能灯带。 */
esp_err_t light_driver_init(int initial_percent)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    // 先将 STBY 的输出锁存值写为低，再把引脚切到输出模式，避免配置期间误点亮。
    ESP_RETURN_ON_ERROR(gpio_set_level(APP_LIGHT_PIN_STBY, 0), TAG, "STBY low failed");
    const gpio_config_t pins = {
        .pin_bit_mask = (1ULL << APP_LIGHT_PIN_STBY) |
                        (1ULL << APP_LIGHT_PIN_IN1) |
                        (1ULL << APP_LIGHT_PIN_IN2),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&pins), TAG, "GPIO config failed");
    ESP_RETURN_ON_ERROR(gpio_set_level(APP_LIGHT_PIN_IN1, 1), TAG, "AIN1 high failed");
    ESP_RETURN_ON_ERROR(gpio_set_level(APP_LIGHT_PIN_IN2, 0), TAG, "AIN2 low failed");

    // 定时器决定周期和分辨率，通道负责把指定占空比输出到 PWMA。
    const ledc_timer_config_t timer = {
        .speed_mode = LIGHT_LEDC_MODE,
        .timer_num = LIGHT_LEDC_TIMER,
        .duty_resolution = APP_LIGHT_PWM_DUTY_RES_BITS,
        .freq_hz = APP_LIGHT_PWM_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "PWM timer config failed");

    const ledc_channel_config_t channel = {
        .gpio_num = APP_LIGHT_PIN_PWM,
        .speed_mode = LIGHT_LEDC_MODE,
        .channel = LIGHT_LEDC_CHANNEL,
        .timer_sel = LIGHT_LEDC_TIMER,
        .intr_type = LEDC_INTR_DISABLE,
        .duty = brightness_to_duty(initial_percent),
        .hpoint = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel), TAG, "PWM channel config failed");

    // 前面的配置一旦失败就提前返回，只有方向和 PWM 都就绪后才使能驱动。
    ESP_RETURN_ON_ERROR(gpio_set_level(APP_LIGHT_PIN_STBY, 1), TAG, "STBY high failed");
    s_initialized = true;
    return ESP_OK;
}

/** @brief 根据目标亮度更新 LEDC 占空比，使灯带在下一个 PWM 周期切换亮度。 */
esp_err_t light_driver_set_brightness(int percent)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    // LEDC 分两步更新。先写入新计数，再通知硬件从下一个 PWM 周期开始使用。
    uint32_t duty = brightness_to_duty(percent);
    ESP_RETURN_ON_ERROR(ledc_set_duty(LIGHT_LEDC_MODE, LIGHT_LEDC_CHANNEL, duty),
                        TAG, "PWM duty write failed");
    return ledc_update_duty(LIGHT_LEDC_MODE, LIGHT_LEDC_CHANNEL);
}
