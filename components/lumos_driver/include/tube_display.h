#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "board_config.h"

/**
 * @brief 启动时调用一次。先熄灭四位数码管，再启动 GPTimer 循环扫描。
 * @return 成功返回 ESP_OK，重复初始化返回 ESP_ERR_INVALID_STATE，
 *         其他错误由 GPIO 或 GPTimer 驱动返回。
 */
esp_err_t tube_display_init(void);

/**
 * @brief 初始化成功后在任务中调用。提交的四位数字从下一轮扫描开始生效。
 * @param digits 从左到右的四个数字，每个取值 0～9。函数返回后可复用数组。
 * @param dp_mask bit0～bit3 从左到右控制小数点，1 为点亮，0 为熄灭。
 * @return 提交成功返回 ESP_OK，未初始化返回 ESP_ERR_INVALID_STATE，
 *         参数无效返回 ESP_ERR_INVALID_ARG 并保留原显示。
 */
esp_err_t tube_display_show(const uint8_t digits[APP_TUBE_DIGIT_COUNT], uint8_t dp_mask);

/**
 * @brief 在任务中清除数字和小数点，下一轮起全灭，扫描定时器继续运行。
 * @return 提交成功返回 ESP_OK，未初始化返回 ESP_ERR_INVALID_STATE。
 */
esp_err_t tube_display_clear(void);
