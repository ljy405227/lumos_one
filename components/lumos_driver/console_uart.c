#include "console_uart.h"

#include "driver/uart.h"
#include "board_config.h"

/** @brief 安装 UART1 驱动，设置通信参数并将收发信号连接到指定引脚。 */
esp_err_t console_uart_init(void)
{
    const uart_config_t config = {
        .baud_rate = APP_CONSOLE_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    // 只分配接收环形缓冲区。发送直接写硬件 FIFO，接收任务阻塞读字节，无需事件队列。
    esp_err_t err = uart_driver_install(APP_CONSOLE_UART_NUM, APP_CONSOLE_RX_BUF_SIZE,
                                        0, 0, NULL, 0);
    if (err != ESP_OK) {
        return err;
    }

    err = uart_param_config(APP_CONSOLE_UART_NUM, &config);
    if (err == ESP_OK) {
        err = uart_set_pin(APP_CONSOLE_UART_NUM, APP_CONSOLE_PIN_TX, APP_CONSOLE_PIN_RX,
                           UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    }
    if (err != ESP_OK) {
        // 驱动已安装，但参数或引脚配置失败。释放本次申请的资源，保留原始错误码。
        uart_driver_delete(APP_CONSOLE_UART_NUM);
    }
    return err;
}

/** @brief 在指定的等待时间内从 UART1 读取一个字节，供接收任务逐字节组行。 */
int console_uart_read_byte(uint8_t *byte, TickType_t wait)
{
    // 每次只等一个字节，让中间层收到换行符就能立即处理这一行。
    return uart_read_bytes(APP_CONSOLE_UART_NUM, byte, 1, wait);
}

/** @brief 按原始字节发送终端文本或光标控制序列，不额外添加换行符。 */
int console_uart_write(const char *data, size_t length)
{
    return uart_write_bytes(APP_CONSOLE_UART_NUM, data, length);
}
