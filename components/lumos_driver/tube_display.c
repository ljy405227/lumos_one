#include "tube_display.h"

#include <stdbool.h>
#include <stddef.h>
#include "driver/gpio.h"
#include "driver/gptimer.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"

// 共阳段码低电平点亮，bit0～bit6 对应 a～g，bit7 对应小数点。
// 只在任务中查表，扫描中断不需要读取 Flash 中的常量表。
static const uint8_t s_digit_codes[10] = {
    0xC0, 0xF9, 0xA4, 0xB0, 0x99,  // 0 1 2 3 4
    0x92, 0x82, 0xF8, 0x80, 0x90,  // 5 6 7 8 9
};

#define TUBE_SEGMENTS_OFF  0xFFu
#define TUBE_DIGITS_OFF    0x00u

static const char *TAG = "tube";
static gptimer_handle_t s_scan_timer;

// 一帧用一个 32 位整数保存，最低字节是最左一位的段码。全 1 表示四位全灭。
_Static_assert(APP_TUBE_DIGIT_COUNT == 4, "One frame holds exactly four digits");
static DRAM_ATTR uint32_t s_pending_frame = UINT32_MAX;
static DRAM_ATTR uint32_t s_scan_frame;
static DRAM_ATTR uint8_t s_scan_index;
static DRAM_ATTR portMUX_TYPE s_frame_lock = portMUX_INITIALIZER_UNLOCKED;

/**
 * @brief 向两片级联的 74HC595 发送段码和位选，并同时锁存输出。
 * 先送远端的段码，再送近端的位选，均为最高位先出。
 * SCK 和 RCK 空闲时保持低电平。16 位移完后才锁存，输出不会跟随移位过程变化。
 */
static void IRAM_ATTR latch_output(uint8_t segments, uint8_t digit_mask)
{
    uint16_t word = ((uint16_t)segments << 8) | digit_mask;
    for (uint16_t bit = 0x8000u; bit != 0; bit >>= 1) {
        gpio_set_level(APP_TUBE_PIN_DIO, (word & bit) != 0);
        gpio_set_level(APP_TUBE_PIN_SCK, 1);
        gpio_set_level(APP_TUBE_PIN_SCK, 0);
    }
    gpio_set_level(APP_TUBE_PIN_RCK, 1);
    gpio_set_level(APP_TUBE_PIN_RCK, 0);
}

/** @brief GPTimer 中断回调，每次先熄灭上一位，再输出当前位并推进扫描位置。 */
static bool IRAM_ATTR scan_digit(gptimer_handle_t timer,
                                 const gptimer_alarm_event_data_t *event, void *context)
{
    // 先关掉上一位。下一组 16 位移入期间保持全灭，避免切换时串光。
    latch_output(TUBE_SEGMENTS_OFF, TUBE_DIGITS_OFF);

    // 只在最左一位开始前接收新帧，避免同一轮内显示两次提交的不同数字。
    // 临界区内只复制一个整数，移位和 GPIO 操作都在临界区外。
    uint8_t index = s_scan_index;
    if (index == 0) {
        portENTER_CRITICAL_ISR(&s_frame_lock);
        s_scan_frame = s_pending_frame;
        portEXIT_CRITICAL_ISR(&s_frame_lock);
    }

    uint8_t segments = (uint8_t)(s_scan_frame >> (8u * index));
    if (segments != TUBE_SEGMENTS_OFF) {
        latch_output(segments, APP_TUBE_DIGIT_MASK(index));
    }
    s_scan_index = (index + 1u) % APP_TUBE_DIGIT_COUNT;
    return false;  // 回调未唤醒任何任务。
}

/** @brief 初始化三根控制线，向数码管写入全灭状态并启动逐位扫描定时器。 */
esp_err_t tube_display_init(void)
{
    if (s_scan_timer != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    const gpio_config_t pins = {
        .pin_bit_mask = (1ULL << APP_TUBE_PIN_DIO) |
                        (1ULL << APP_TUBE_PIN_SCK) |
                        (1ULL << APP_TUBE_PIN_RCK),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&pins), TAG, "GPIO config failed");
    ESP_RETURN_ON_ERROR(gpio_set_level(APP_TUBE_PIN_SCK, 0), TAG, "SCK init failed");
    ESP_RETURN_ON_ERROR(gpio_set_level(APP_TUBE_PIN_RCK, 0), TAG, "RCK init failed");
    // 复位后 595 可能保留上一位输出，先把全灭状态实际写入锁存器。
    latch_output(TUBE_SEGMENTS_OFF, TUBE_DIGITS_OFF);

    // 1 MHz 对应每计数 1 µs，硬件到期自动从 0 重新计数，无需任务延时。
    const gptimer_config_t config = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = 1000000,
    };
    const gptimer_event_callbacks_t callbacks = {
        .on_alarm = scan_digit,
    };
    const gptimer_alarm_config_t alarm = {
        .alarm_count = APP_TUBE_SCAN_PERIOD_US,
        .reload_count = 0,
        .flags.auto_reload_on_alarm = true,
    };
    gptimer_handle_t timer;
    esp_err_t ret;
    ESP_RETURN_ON_ERROR(gptimer_new_timer(&config, &timer), TAG, "Timer allocation failed");
    ESP_GOTO_ON_ERROR(gptimer_register_event_callbacks(timer, &callbacks, NULL),
                      delete_timer, TAG, "Callback registration failed");
    ESP_GOTO_ON_ERROR(gptimer_set_alarm_action(timer, &alarm), delete_timer, TAG, "Alarm config failed");
    ESP_GOTO_ON_ERROR(gptimer_enable(timer), disable_timer, TAG, "Timer enable failed");
    ESP_GOTO_ON_ERROR(gptimer_start(timer), disable_timer, TAG, "Timer start failed");
    s_scan_timer = timer;
    return ESP_OK;

    // 回收已申请的定时器，启动失败时数码管保持全灭，其他模块可继续工作。
disable_timer:
    gptimer_disable(timer);
delete_timer:
    gptimer_del_timer(timer);
    return ret;
}

/** @brief 将完整的四位段码写入待显示缓存，供扫描中断在下一轮开始时读取。 */
static void submit_frame(uint32_t frame)
{
    portENTER_CRITICAL(&s_frame_lock);
    s_pending_frame = frame;
    portEXIT_CRITICAL(&s_frame_lock);
}

/** @brief 校验四位数字和小数点掩码，编码为一帧后提交显示。 */
esp_err_t tube_display_show(const uint8_t digits[APP_TUBE_DIGIT_COUNT], uint8_t dp_mask)
{
    if (s_scan_timer == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (digits == NULL || (dp_mask >> APP_TUBE_DIGIT_COUNT) != 0) {
        return ESP_ERR_INVALID_ARG;
    }

    // 在局部变量中完成校验和编码，任一位输入无效都不会改动正在显示的内容。
    uint32_t frame = 0;
    for (unsigned i = 0; i < APP_TUBE_DIGIT_COUNT; ++i) {
        if (digits[i] > 9) {
            return ESP_ERR_INVALID_ARG;
        }
        uint8_t segments = s_digit_codes[digits[i]];
        if (dp_mask & (1u << i)) {
            segments &= 0x7Fu;  // 将小数点对应的 bit7 拉低。
        }
        frame |= (uint32_t)segments << (8u * i);
    }
    submit_frame(frame);
    return ESP_OK;
}

/** @brief 提交全灭帧，熄灭所有数字和小数点，同时保持定时扫描。 */
esp_err_t tube_display_clear(void)
{
    if (s_scan_timer == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    submit_frame(UINT32_MAX);
    return ESP_OK;
}
