#pragma once

#include "esp_err.h"

/**
 * @brief 启动时配置 TB6612 和 LEDC，按指定亮度使能灯带。
 * @param initial_percent 开机 PWM 占空比（%），限幅规则与调光接口相同。
 * @return 成功返回 ESP_OK，重复初始化返回 ESP_ERR_INVALID_STATE，
 *         配置失败返回 GPIO 或 LEDC 的错误码。
 */
esp_err_t light_driver_init(int initial_percent);

/**
 * @brief 立即设置灯带亮度。初始化成功后调用，同一时刻只允许一个任务调光。
 * @param percent PWM 占空比（%）。小于等于 0 关灯，大于等于 100 全亮。
 * @return 成功返回 ESP_OK，未初始化返回 ESP_ERR_INVALID_STATE，
 *         写入失败返回 LEDC 的错误码。
 */
esp_err_t light_driver_set_brightness(int percent);

/**
 * @brief 在初始化后与调光操作串行调用，读取最近一次成功写入的亮度。
 * @return 已生效的目标占空比，单位为百分比（0～100）。灯控未初始化时返回 -1。
 */
int light_driver_get_brightness(void);
