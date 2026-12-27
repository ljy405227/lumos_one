# Lumos

使用 ESP32-S3 和 ESP-IDF v5.3.1，参考 `lumos_one` 逐个建立功能。当前支持 UART1 文本收发、灯带 PWM 调光、Wi-Fi 联网和四位数码管时钟。

## 网络对时与数码管时钟

显示北京时间（UTC+8），采用 24 小时制。四位数字依次表示小时和分钟，保留前导零。第二位小数点亮 1 秒、灭 1 秒。例如早上 8 点 05 分，数码管在 `08.05` 和 `0805` 之间切换，只有小数点闪烁。

| 状态 | 数码管及校时行为 |
| --- | --- |
| 上电或复位后尚未对时 | 全部熄灭，包括已连 Wi-Fi 但时间服务器尚未响应的阶段 |
| 首次获取 IP | 启动 SNTP，收到有效时间后点亮数码管 |
| 正常联网 | 系统时钟持续走时，每小时向服务器校准一次 |
| 已对时后断网 | 继续使用本机系统时钟，断网期间可能出现少量漂移 |
| 重新获取 IP | 重新发起校时，等待响应期间继续显示时间 |

服务器和时区在 `components/lumos_middleware/include/middleware_config.h` 中配置。默认服务器为 `ntp.aliyun.com`，POSIX 时区字符串为 `CST-8`。校准间隔由 `CONFIG_LWIP_SNTP_UPDATE_DELAY` 控制，当前为 3600000 毫秒。网络请求失败时 lwIP 自动退避重试。

### 实机检查

1. 复位后确认数码管先熄屏。UART1 应先打印 Wi-Fi 获取的 IP，再提示 `SNTP 正在对时`。
2. 看到 `SNTP 对时成功，北京时间 …` 后，对照串口时间检查数码管的小时、分钟和第二位小数点。整分钟切换时，四位应一起更新。
3. 对时后断开热点，观察跨分钟时显示是否继续走时。恢复热点后应再次看到对时结果。
4. 如果已获得 IP 但始终熄屏，查看 UART1 是否有时钟或 SNTP 启动错误。若一直等不到对时成功，检查网络能否解析服务器域名并访问 UDP 123 端口。

## 四位数码管驱动

模块使用四位共阳数码管和两片级联的 74HC595。信号线接模块标有 DIO 的输入端。

| 模块信号 | ESP32-S3 | 用途 |
| --- | --- | --- |
| DIO | GPIO4 | 串行数据，先送段码再送位选，均为高位先出 |
| SCK | GPIO5 | 上升沿移入一位数据 |
| RCK | GPIO6 | 移满 16 位后，上升沿统一更新输出 |

### 扫描与更新

1. `tube_display_init()` 先锁存全灭状态，再启动一个 GPTimer。定时器每 500 µs 触发一次，四位扫描一轮需 2 ms，标称整屏刷新率为 500 Hz。
2. 首次对时后，`clock_display_task` 按系统时间计算下一整秒的等待时长。每到整秒或收到新的校时通知，就调用 `tube_display_show()` 提交四位数字和小数点掩码。驱动在新一轮扫描开始时统一换帧。
3. 每次换位先送 `0xFF00` 关掉所有段和位选，再送下一位的段码和位选。调用 `tube_display_clear()` 可清屏，定时器继续运行。

扫描中断和 GPIO 输出函数使用内部 RAM，相关选项为 `CONFIG_GPTIMER_ISR_IRAM_SAFE` 和 `CONFIG_GPIO_CTRL_FUNC_IN_IRAM`。中断中只做换帧和输出，避免等待任务调度或在中断内打印日志。

## Wi-Fi 联网

设备以 STA 模式连接 2.4 GHz 的 WPA2/WPA3 个人网络，由路由器通过 DHCP 分配 IPv4 地址。先启动串口、灯控和数码管，再启动 Wi-Fi。应用入口无需等待联网。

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
├── sdkconfig.defaults                 芯片、控制台与中断相关默认配置
├── main/
│   ├── main.c                         启动串口、灯控、时钟和 Wi-Fi
│   ├── Kconfig.projbuild              Wi-Fi 网络配置菜单
│   ├── app_config.h                   任务栈大小与优先级
│   └── app_tasks.c / app_tasks.h       集中创建 FreeRTOS 任务
└── components/
    ├── lumos_driver/
    │   ├── console_uart.c             UART1 初始化、收发和格式化输出
    │   ├── light_driver.c             TB6612 使能、PWM 配置与亮度换算
    │   ├── tube_display.c             数码管段码、锁存和定时扫描
    │   └── include/
    │       ├── board_config.h         引脚、串口、PWM 与数码管扫描参数
    │       ├── console_uart.h         串口驱动接口
    │       ├── light_driver.h         灯带初始化和亮度设置接口
    │       ├── tube_display.h         数码管初始化、显示和清屏接口
    │       └── app_log.h              APP_LOG 应用日志
    └── lumos_middleware/
        ├── clock/clock_display.c      时分拆位、小数点和整秒刷新
        ├── console/serial_console.c   组行、超时处理、测试回包
        ├── net/time_manager.c         时区、SNTP 启动和校时通知
        ├── net/wifi_manager.c         连接路由器、获取 IP 和断线重连
        └── include/
            ├── clock_display.h        时钟显示任务入口
            ├── middleware_config.h    串口、Wi-Fi、对时服务器与时区
            ├── serial_console.h       串口任务入口
            ├── time_manager.h         对时接口
            └── wifi_manager.h         Wi-Fi 启动接口
```

后续按功能添加文件。硬件读写放在 `lumos_driver`，协议解析和业务处理放在 `lumos_middleware`，由 `main` 负责初始化和启动。各组件的 `CMakeLists.txt` 单独登记源文件和依赖。
