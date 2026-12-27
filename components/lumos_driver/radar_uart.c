#include "radar_uart.h"

#include "driver/uart.h"
#include "board_config.h"

/** @brief 安装 UART2 驱动，配置雷达所需的 115200 8N1 通信和收发引脚。 */
esp_err_t radar_uart_init(void)
{
    const uart_config_t config = {
        .baud_rate = APP_RADAR_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t err = uart_driver_install(APP_RADAR_UART_NUM, APP_RADAR_RX_BUF_SIZE,
                                        0, 0, NULL, 0);
    if (err != ESP_OK) {
        return err;
    }

    err = uart_param_config(APP_RADAR_UART_NUM, &config);
    if (err == ESP_OK) {
        err = uart_set_pin(APP_RADAR_UART_NUM, APP_RADAR_PIN_TX, APP_RADAR_PIN_RX,
                           UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    }
    if (err != ESP_OK) {
        // 仅释放本次安装的驱动，避免安装失败时误删已有的串口。
        uart_driver_delete(APP_RADAR_UART_NUM);
    }
    return err;
}

/** @brief 在没有收发任务使用 UART2 时撤销驱动安装。 */
esp_err_t radar_uart_deinit(void)
{
    return uart_driver_delete(APP_RADAR_UART_NUM);
}

/** @brief 从 UART2 取出原始字节，组帧和校验交给中间层处理。 */
int radar_uart_read(uint8_t *buffer, size_t capacity, TickType_t wait)
{
    return uart_read_bytes(APP_RADAR_UART_NUM, buffer, capacity, wait);
}

/** @brief 按二进制长度写入 UART2，保留配置命令中的零字节。 */
esp_err_t radar_uart_write(const uint8_t *frame, size_t length)
{
    return uart_write_bytes(APP_RADAR_UART_NUM, frame, length) == (int)length ? ESP_OK : ESP_FAIL;
}
