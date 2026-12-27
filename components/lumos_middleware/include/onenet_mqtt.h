#pragma once

/**
 * @brief Wi-Fi 启动后运行的 OneNET 任务，等待获取 IP，处理灯控命令并定时上报读数。
 * @param arg 未使用，创建任务时传入 NULL。
 * @note 只创建一个实例。未配置设备身份或 Wi-Fi 时跳过云端功能，保留本地功能。
 */
void onenet_mqtt_task(void *arg);
