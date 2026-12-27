#include "wifi_manager.h"

#include <stdbool.h>
#include <string.h>
#include "esp_check.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/event_groups.h"
#include "nvs_flash.h"
#include "sdkconfig.h"
#include "app_log.h"
#include "middleware_config.h"
#include "time_manager.h"

#define WIFI_HAS_IP  (1u << 0)

static const char *TAG = "wifi_manager";
static esp_timer_handle_t s_retry_timer;
static EventGroupHandle_t s_network;

/** @brief 等待或检查当前网络状态，保留已经到达的获取 IP 事件。 */
bool wifi_manager_wait_for_ip(TickType_t wait)
{
    return s_network != NULL &&
           (xEventGroupWaitBits(s_network, WIFI_HAS_IP, pdFALSE, pdTRUE, wait) & WIFI_HAS_IP) != 0;
}

/** @brief 用单次定时器安排下一次 Wi-Fi 重连，让系统事件循环在等待期间继续工作。 */
static void schedule_retry(void)
{
    esp_err_t err = esp_timer_start_once(s_retry_timer, APP_WIFI_RETRY_INTERVAL_MS * 1000ULL);
    // 已有一次重试在等待时，无需重复排队。
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "Retry timer failed: %s", esp_err_to_name(err));
    }
}

/** @brief 重试定时器到期时发起 Wi-Fi 连接，若驱动拒绝请求则再次安排重试。 */
static void retry_connect(void *arg)
{
    // 请求被驱动拒绝时不会等到断线事件，需要自行安排下次尝试。
    if (esp_wifi_connect() != ESP_OK) {
        schedule_retry();
    }
}

/** @brief 将 Wi-Fi 驱动的断线原因码转换为便于串口排查的中文说明。 */
static const char *disconnect_reason(int reason)
{
    switch (reason) {
    case WIFI_REASON_NO_AP_FOUND:
        return "未找到热点";
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        return "认证失败或握手超时";
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        return "热点安全模式不匹配";
    default:
        return "连接中断";
    }
}

/** @brief 处理 Wi-Fi 和 IP 事件，驱动首次连接、断线重试和获取 IP 后的网络校时。 */
static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    // 只有默认事件循环读写此标记。连续失败只提示一次，拿到 IP 后恢复提示。
    static bool retrying;

    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = data;
        retrying = false;
        APP_LOG("Wi-Fi 已连接，IP 为 " IPSTR, IP2STR(&event->ip_info.ip));
        // 有 IP 就能启动 MQTT，与 SNTP 是否对时成功无关。
        xEventGroupSetBits(s_network, WIFI_HAS_IP);
        // 已获取 IP 才能发起网络对时。这里不阻塞等待服务器响应。
        esp_err_t err = time_manager_request_sync();
        if (err == ESP_OK) {
            APP_LOG("SNTP 正在对时，服务器 %s", APP_NTP_SERVER_NAME);
        } else {
            APP_LOG("SNTP 启动失败，%s", esp_err_to_name(err));
        }
        return;
    }
    if (base != WIFI_EVENT) {
        return;
    }

    if (id == WIFI_EVENT_STA_DISCONNECTED || id == WIFI_EVENT_STA_STOP) {
        xEventGroupClearBits(s_network, WIFI_HAS_IP);
    }
    if (id == WIFI_EVENT_STA_START) {
        APP_LOG("Wi-Fi 正在连接");
        esp_err_t err = esp_wifi_connect();
        if (err == ESP_OK) {
            return;  // 驱动已接收请求，连接结果稍后由事件通知。
        }
        APP_LOG("Wi-Fi 连接请求失败（%s），将自动重试", esp_err_to_name(err));
    } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        if (!retrying) {
            const wifi_event_sta_disconnected_t *event = data;
            APP_LOG("Wi-Fi %s（原因码 %d），将自动重试",
                    disconnect_reason(event->reason), event->reason);
        }
    } else {
        // 关联成功后由 DHCP 获取地址。取消可能尚未触发的重试，避免重复连接。
        if (id == WIFI_EVENT_STA_CONNECTED || id == WIFI_EVENT_STA_STOP) {
            esp_timer_stop(s_retry_timer);
        }
        return;
    }

    retrying = true;
    schedule_retry();
}

/** @brief 读取本机网络配置，初始化网络栈和 STA 接口，注册回调并启动 Wi-Fi。 */
esp_err_t wifi_manager_start(void)
{
    const size_t ssid_len = sizeof(CONFIG_APP_WIFI_SSID) - 1;
    const size_t password_len = sizeof(CONFIG_APP_WIFI_PASSWORD) - 1;
    wifi_config_t config = {0};
    if (ssid_len == 0 || password_len == 0) {
        APP_LOG("未填写 Wi-Fi 配置，跳过联网");
        return ESP_OK;
    }

    // 按字节检查，避免截断网络名或密码。最大长度的 SSID 可以占满 32 个字节。
    if (ssid_len > sizeof(config.sta.ssid) || password_len > sizeof(config.sta.password)) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(config.sta.ssid, CONFIG_APP_WIFI_SSID, ssid_len);
    memcpy(config.sta.password, CONFIG_APP_WIFI_PASSWORD, password_len);
    config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;

    // 只初始化 NVS。分区异常时返回错误，保留其他模块已经写入的数据。
    ESP_RETURN_ON_ERROR(nvs_flash_init(), TAG, "NVS init failed");
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "Network stack init failed");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "Event loop init failed");

    // 分步创建默认 STA 接口，使配置错误可以返回给 main，避免直接终止程序。
    esp_err_t ret = ESP_ERR_NO_MEM;
    const esp_netif_config_t netif_config = ESP_NETIF_DEFAULT_WIFI_STA();
    esp_netif_t *sta = esp_netif_new(&netif_config);
    if (!sta) {
        goto delete_loop;
    }
    ESP_GOTO_ON_ERROR(esp_netif_attach_wifi_station(sta), destroy_sta, TAG, "STA attach failed");
    ESP_GOTO_ON_ERROR(esp_wifi_set_default_wifi_sta_handlers(), destroy_sta, TAG, "STA handlers failed");

    wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();
    ESP_GOTO_ON_ERROR(esp_wifi_init(&init_config), destroy_sta, TAG, "Wi-Fi init failed");
    // 每次启动从本机构建配置加载，避免再把本次网络凭据写入 NVS。
    ESP_GOTO_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), deinit_wifi, TAG, "Wi-Fi storage failed");
    ESP_GOTO_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), deinit_wifi, TAG, "STA mode failed");
    ESP_GOTO_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &config), deinit_wifi, TAG, "STA config failed");

    // 驱动启动后随时可能收到 STA_START，必须提前准备好重试定时器和事件回调。
    s_network = xEventGroupCreate();
    if (!s_network) {
        ret = ESP_ERR_NO_MEM;
        goto deinit_wifi;
    }
    const esp_timer_create_args_t timer = {
        .callback = retry_connect,
        .name = "wifi_retry",
    };
    ESP_GOTO_ON_ERROR(esp_timer_create(&timer, &s_retry_timer), delete_network, TAG, "Timer init failed");
    ESP_GOTO_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL),
                      delete_timer, TAG, "Wi-Fi handler failed");
    ESP_GOTO_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL),
                      unregister_wifi, TAG, "IP handler failed");
    ESP_GOTO_ON_ERROR(esp_wifi_start(), unregister_ip, TAG, "Wi-Fi start failed");
    return ESP_OK;

    // 启动失败时按创建的逆序回收本模块资源，保留最初的错误码。
unregister_ip:
    esp_event_handler_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler);
unregister_wifi:
    esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler);
delete_timer:
    esp_timer_delete(s_retry_timer);
    s_retry_timer = NULL;
delete_network:
    vEventGroupDelete(s_network);
    s_network = NULL;
deinit_wifi:
    esp_wifi_deinit();
destroy_sta:
    esp_netif_destroy_default_wifi(sta);
delete_loop:
    esp_event_loop_delete_default();
    return ret;
}
