#pragma once

// UART0 和板载 USB 保留给系统控制台。UART1 连接外部 USB 转串口模块。
#define APP_CONSOLE_UART_NUM     1
#define APP_CONSOLE_PIN_TX       11    // 接模块 RX
#define APP_CONSOLE_PIN_RX       12    // 接模块 TX
#define APP_CONSOLE_BAUD_RATE    115200
#define APP_CONSOLE_RX_BUF_SIZE  1024  // 驱动接收缓冲区
#define APP_CONSOLE_TX_BUF_SIZE  512   // 单次格式化输出，含字符串结束符

// R60ABD1 使用独立的 UART2。以下收发方向均以 ESP32-S3 为准。
#define APP_RADAR_UART_NUM     2
#define APP_RADAR_PIN_TX       10    // 接雷达 RX
#define APP_RADAR_PIN_RX       9     // 接雷达 TX
#define APP_RADAR_BAUD_RATE    115200
#define APP_RADAR_RX_BUF_SIZE  1024  // 驱动接收缓冲区，单位为字节

// 12 V 灯带接 TB6612 的 A 通道，方向固定，亮度由 PWMA 控制。
#define APP_LIGHT_PIN_PWM             15    // PWMA
#define APP_LIGHT_PIN_IN1             16    // AIN1，工作时为高
#define APP_LIGHT_PIN_IN2             17    // AIN2，工作时为低
#define APP_LIGHT_PIN_STBY            18    // STBY，低电平待机，高电平使能
#define APP_LIGHT_PWM_FREQ_HZ         5000  // PWM 频率，单位 Hz
#define APP_LIGHT_PWM_DUTY_RES_BITS   10    // 每个 PWM 周期分为 1024 个计数

// 四位共阳数码管，两片 74HC595 级联。位选高有效，最右一位接 bit0。
#define APP_TUBE_PIN_DIO         4    // 串行数据
#define APP_TUBE_PIN_SCK         5    // 移位时钟，上升沿采样 DIO
#define APP_TUBE_PIN_RCK         6    // 锁存时钟，上升沿更新输出
#define APP_TUBE_DIGIT_COUNT     4
#define APP_TUBE_SCAN_PERIOD_US  500  // 每 500 µs 切换一位，四位一轮 2 ms
#define APP_TUBE_DIGIT_MASK(index)  (1u << (APP_TUBE_DIGIT_COUNT - 1u - (index)))
