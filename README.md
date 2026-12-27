# Lumos

使用 ESP32-S3 和 ESP-IDF v5.3.1，参考 `lumos_one` 逐个建立功能。当前支持 UART1 文本收发、灯带 PWM 调光和 Wi-Fi 联网。

## Wi-Fi 联网

设备以 STA 模式连接 2.4 GHz 的 WPA2/WPA3 个人网络，由路由器通过 DHCP 分配 IPv4 地址。先启动串口和灯控，再启动 Wi-Fi。应用入口无需等待联网。

在 `menuconfig → Lumos Wi-Fi` 中修改网络名称和密码。两项配置默认留空，缺少任意一项时跳过联网。当前配置保存在本机 `sdkconfig` 中，删除后需要重新填写。密码会进入构建产物，分享工程时请排除本机配置、构建目录和固件。

### 验证连接与重连

1. 烧录后打开外接 UART1 串口，设置为 115200、8N1，使用 UTF-8 显示。复位后应看到 `Wi-Fi 正在连接`，随后是 `Wi-Fi 已连接，IP 为 …`。以拿到 IP 作为接入局域网的判断依据。
2. 暂时关闭热点。UART1 会提示一次断线原因和原因码。每次连接失败后等待 5 秒再试，连续失败时不重复打印相同的重试提示。此时发送 `ping` 仍应收到 `pong`。
3. 恢复热点，无需复位。重新拿到 IP 后，UART1 应再次打印地址。

若出现 `Wi-Fi 启动失败`，请根据错误码查看系统日志。初始化 NVS 失败时，固件会保留分区内容并跳过联网。

## 灯带控制

每次上电或复位，`main/main.c` 调用 `light_driver_init(0)`，灯带初始关闭。调光由 LEDC 硬件持续输出，无需单独的 FreeRTOS 任务。

12 V 灯带接 TB6612 A 通道的 OUT1、OUT2。控制引脚定义在 `components/lumos_driver/include/board_config.h`。

| TB6612 | ESP32-S3 | 作用 |
| --- | --- | --- |
| PWMA | GPIO15 | 5 kHz、10 位 PWM，使用低速定时器 0 和通道 0 |
| AIN1 | GPIO16 | 高电平 |
| AIN2 | GPIO17 | 低电平 |
| STBY | GPIO18 | 初始化时拉低，方向和 PWM 就绪后拉高 |

亮度直接表示 PWM 占空比，取消了 `lumos_one` 的 799 档上限。每周期共 1024 个计数。调用 `light_driver_set_brightness(30)` 后，高电平计数为 307，测量 GPIO15 应看到约 5 kHz、29.98% 占空比，每个 200 µs 周期内高电平约 60 µs。

初始化成功后，其他模块可包含 `light_driver.h`，在同一任务中调用调光接口。例如设置为 50% 时使用 `esp_err_t err = light_driver_set_brightness(50);`，返回 `ESP_OK` 表示更新成功。输入小于等于 0 时关灯，大于等于 100 时持续全亮。复位后恢复开机亮度。

串口仍只提供原有文本测试，发送亮度数字不会调光。若灯控初始化报错，可在系统控制台查看错误，UART1 仍可响应 `ping`。

## 串口接线

板载 USB 用于烧录和查看 ESP-IDF 系统日志。UART1 连接独立的 **3.3 V 逻辑电平** USB 转串口模块，设置为 **115200、8N1、无流控**。

| ESP32-S3 | USB 转串口模块 |
| --- | --- |
| GPIO11（UART1 TX） | RX |
| GPIO12（UART1 RX） | TX |
| GND | GND |

开发板和模块分别通过 USB 供电时，只接表中的三根线。串口助手选择外接模块对应的端口。板载 USB 的端口用于系统监视，无法在该端口测试 UART1 的 `ping`。

## 验证收发

1. 烧录后，打开外接模块的串口，关闭本地回显，再复位开发板。UART1 应收到一条带文件名、行号和函数名的 `Lumos ready. Send ping to test UART1.` 提示。
2. 发送小写 `ping` 加回车或换行，应收到 `pong`。再发送 `hello`，应收到 `echo: hello`。
3. 发送不带换行的 `ping`，最后一个字节后约 1 秒应收到 `pong`。
4. 发送 96 个英文字母加换行，应收到一次 `error: line too long`。下一行再发 `ping`，应正常收到 `pong`。

支持 CR、LF 和 CRLF，忽略空行。每行最多 95 字节，按字节计算中文长度。超长或含非法控制字符的输入会整行丢弃。回包统一以 CRLF 结尾。

## 工程结构

```text
lumos/
├── CMakeLists.txt
├── sdkconfig.defaults                 ESP32-S3 与系统控制台默认配置
├── main/
│   ├── main.c                         启动串口、灯控和 Wi-Fi
│   ├── Kconfig.projbuild              Wi-Fi 网络配置菜单
│   ├── app_config.h                   任务栈大小与优先级
│   └── app_tasks.c / app_tasks.h       集中创建 FreeRTOS 任务
└── components/
    ├── lumos_driver/
    │   ├── console_uart.c             UART1 初始化、收发和格式化输出
    │   ├── light_driver.c             TB6612 使能、PWM 配置与亮度换算
    │   └── include/
    │       ├── board_config.h         板级引脚、串口与 PWM 参数
    │       ├── console_uart.h         串口驱动接口
    │       ├── light_driver.h         灯带初始化和亮度设置接口
    │       └── app_log.h              APP_LOG 应用日志
    └── lumos_middleware/
        ├── console/serial_console.c   组行、超时处理、测试回包
        ├── net/wifi_manager.c         连接路由器、获取 IP 和断线重连
        └── include/
            ├── middleware_config.h    串口行长度、超时与 Wi-Fi 重试间隔
            ├── serial_console.h       串口任务入口
            └── wifi_manager.h         Wi-Fi 启动接口
```

后续按功能添加文件。硬件读写放在 `lumos_driver`，协议解析和业务处理放在 `lumos_middleware`，由 `main` 负责初始化和启动。各组件的 `CMakeLists.txt` 单独登记源文件和依赖。
