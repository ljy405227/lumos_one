#include "onenet_mqtt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "mqtt_client.h"
#include "sdkconfig.h"
#include "console_uart.h"
#include "light_driver.h"
#include "middleware_config.h"
#include "onenet_model.h"
#include "wifi_manager.h"

// 设备身份只在本机 sdkconfig 中配置。固定前缀由编译器拼接，避免运行时截断主题。
#define PROPERTY_PREFIX  "$sys/" CONFIG_APP_ONENET_PRODUCT_ID "/" CONFIG_APP_ONENET_DEVICE_NAME "/thing/property/"
#define TOPIC_POST       PROPERTY_PREFIX "post"
#define TOPIC_POST_REPLY PROPERTY_PREFIX "post/reply"
#define TOPIC_SET        PROPERTY_PREFIX "set"
#define TOPIC_SET_REPLY  PROPERTY_PREFIX "set_reply"

typedef enum {
    CLOUD_CONNECTED,
    CLOUD_DISCONNECTED,
    CLOUD_SUBSCRIBED,
    CLOUD_SET,
    CLOUD_POST_REPLY,
} cloud_event_type_t;

// ESP-MQTT 的 topic 和 data 只在回调期间有效，只把本任务需要的内容复制进队列。
typedef struct {
    cloud_event_type_t type;
    int subscription_id;
    char payload[384];
} cloud_event_t;

// 每次连接重新订阅，只有两个主题都收到成功确认后才开始定时上报。
typedef struct {
    bool connected;
    int set_subscription;    // 0 已确认，正数为待确认的消息号，负数为尚未发送成功
    int reply_subscription;
    int64_t next_subscribe_ms;
    int64_t next_report_ms;
    int64_t last_reply_ms;
    uint32_t last_reply_id;  // 忽略重复回执和上次连接的迟到回执
    int last_code;           // 仅在上报结果变化时提示，正常运行不会每秒刷屏
} cloud_session_t;

// 只由 OneNET 业务任务递增，跨连接保留，避免重连后立刻重用上一条上报编号。
static uint32_t s_report_id;

/** @brief 按实际长度比较 MQTT 主题，避免在没有结束符的接收区上调用 strcmp。 */
static bool topic_matches(const esp_mqtt_event_t *event, const char *topic)
{
    return event->topic && event->topic_len == (int)strlen(topic) &&
           memcmp(event->topic, topic, event->topic_len) == 0;
}

/** @brief 仅接收完整的属性消息，拒绝保留的历史调光指令、分片和内嵌零字节。 */
static bool copy_message(const esp_mqtt_event_t *event, cloud_event_t *message)
{
    if (event->retain) {
        return false;
    }
    if (topic_matches(event, TOPIC_SET)) {
        message->type = CLOUD_SET;
    } else if (topic_matches(event, TOPIC_POST_REPLY)) {
        message->type = CLOUD_POST_REPLY;
    } else {
        return false;
    }
    // 两种下行消息都很短，超出本轮协议容量时整条忽略，绝不执行部分 JSON。
    if (!event->data || event->data_len <= 0 || event->current_data_offset != 0 ||
        event->data_len != event->total_data_len ||
        (size_t)event->data_len >= sizeof(message->payload) ||
        memchr(event->data, '\0', event->data_len)) {
        console_printf("【OneNET】收到不完整或过长的消息，已忽略。\r\n");
        return false;
    }
    memcpy(message->payload, event->data, event->data_len);
    message->payload[event->data_len] = '\0';
    return true;
}

/** @brief 将 MQTT 事件转交业务任务，回调中不等待队列、不操作灯带，也不发送网络消息。 */
static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)base;
    QueueHandle_t inbox = arg;
    const esp_mqtt_event_t *event = data;
    cloud_event_t message = {0};
    static bool error_logged;

    switch (id) {
    case MQTT_EVENT_CONNECTED:
        error_logged = false;
        message.type = CLOUD_CONNECTED;
        break;
    case MQTT_EVENT_DISCONNECTED:
        // 丢弃旧连接还没处理的命令和回执，保证重连后不会重放旧亮度。
        xQueueReset(inbox);
        message.type = CLOUD_DISCONNECTED;
        break;
    case MQTT_EVENT_SUBSCRIBED:
        message.type = CLOUD_SUBSCRIBED;
        if (event->error_handle && event->error_handle->error_type == MQTT_ERROR_TYPE_SUBSCRIBE_FAILED) {
            return;  // 不置为已确认，业务任务会在超时后重试。
        }
        message.subscription_id = event->msg_id;
        break;
    case MQTT_EVENT_DATA:
        if (!copy_message(event, &message)) {
            return;
        }
        break;
    case MQTT_EVENT_ERROR:
        if (!error_logged) {
            error_logged = true;
            if (event->error_handle && event->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
                console_printf("【OneNET】连接被拒绝，返回码 %d。请检查设备身份和令牌有效期。\r\n",
                               event->error_handle->connect_return_code);
            } else {
                console_printf("【OneNET】网络连接异常，将自动重试。\r\n");
            }
        }
        return;
    default:
        return;
    }
    if (xQueueSend(inbox, &message, 0) != pdPASS) {
        console_printf("【OneNET】接收队列已满，本条消息未处理。\r\n");
    }
}

/** @brief 创建唯一的 MQTT 3.1.1 客户端，注册事件后再发起连接，后续断线由客户端自动重连。 */
static esp_mqtt_client_handle_t start_client(QueueHandle_t inbox)
{
    const esp_mqtt_client_config_t config = {
        .broker.address.uri = CONFIG_APP_ONENET_BROKER_URI,
        .credentials.client_id = CONFIG_APP_ONENET_DEVICE_NAME,
        .credentials.username = CONFIG_APP_ONENET_PRODUCT_ID,
        .credentials.authentication.password = CONFIG_APP_ONENET_TOKEN,
        .session.protocol_ver = MQTT_PROTOCOL_V_3_1_1,
        .session.keepalive = 60,
        .network.reconnect_timeout_ms = APP_MQTT_RETRY_MS,
        .network.timeout_ms = 5000,
        .buffer.size = 1024,
    };
    esp_mqtt_client_handle_t client = esp_mqtt_client_init(&config);
    if (!client) {
        return NULL;
    }
    if (esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, mqtt_event_handler, inbox) != ESP_OK ||
        esp_mqtt_client_start(client) != ESP_OK) {
        esp_mqtt_client_destroy(client);
        return NULL;
    }
    return client;
}

/** @brief 分别订阅调光指令和云端回执，已经确认的主题无需重复订阅。 */
static void subscribe_pending(esp_mqtt_client_handle_t client, cloud_session_t *session, int64_t now)
{
    if (session->next_subscribe_ms != 0) {
        console_printf("【OneNET】订阅尚未确认，正在重试。\r\n");
    }
    if (session->set_subscription != 0) {
        session->set_subscription = esp_mqtt_client_subscribe_single(client, TOPIC_SET, 0);
    }
    if (session->reply_subscription != 0) {
        session->reply_subscription = esp_mqtt_client_subscribe_single(client, TOPIC_POST_REPLY, 0);
    }
    session->next_subscribe_ms = now + APP_MQTT_RETRY_MS;
}

/** @brief 对比云端上报回执，只有 OneNET 返回 200 才提示上报成功。 */
static void record_reply(cloud_session_t *session, const onenet_message_t *message, int64_t now)
{
    // 请求号已校验为十进制数字。只接受本次连接发出且比上次已处理回执更新的编号。
    uint64_t id = strtoull(message->id, NULL, 10);
    int code = message->code;
    if (id <= session->last_reply_id || id > s_report_id || code < 0) {
        return;
    }
    session->last_reply_id = (uint32_t)id;
    session->last_reply_ms = now;
    if (code == session->last_code) {
        return;
    }
    session->last_code = code;
    if (code == 200) {
        console_printf("【OneNET】属性上报成功，云端已确认。\r\n");
    } else {
        console_printf("【OneNET】属性上报失败，返回码 %d，请核对物模型。\r\n", code);
    }
}

/** @brief 只上报当前快照，使用 QoS 0 且不保留消息，断网期间不缓存历史读数。 */
static void send_report(esp_mqtt_client_handle_t client, cloud_session_t *session, int64_t now)
{
    radar_snapshot_t radar = radar_get_snapshot();
    char payload[512];
    int length = onenet_encode_report(payload, sizeof(payload), ++s_report_id, &radar,
                                      light_driver_get_brightness());
    if (length < 0 || esp_mqtt_client_publish(client, TOPIC_POST, payload, length, 0, 0) < 0) {
        if (session->last_code != -1) {
            console_printf("【OneNET】属性消息发送失败，下次重发最新读数。\r\n");
        }
        session->last_code = -1;
    } else if (session->last_reply_ms == 0) {
        session->last_reply_ms = now;
    } else if (now - session->last_reply_ms >= APP_MQTT_RETRY_MS && session->last_code != -2) {
        console_printf("【OneNET】尚未收到上报回执，请检查云端消息记录。\r\n");
        session->last_code = -2;
    }
    session->next_report_ms = now + APP_MQTT_REPORT_MS;
}

/** @brief 校验并执行调光，使用原请求号应答，执行成功后马上触发一次最新属性上报。 */
static void set_brightness(esp_mqtt_client_handle_t client, cloud_session_t *session,
                           const onenet_message_t *message)
{
    int code;
    const char *result;
    if (message->brightness < 0) {
        code = 400;
        result = "invalid brightness";
        console_printf("【OneNET】调光指令无效，仅接受 0～100 的整数亮度。\r\n");
    } else if (light_driver_set_brightness(message->brightness) != ESP_OK) {
        code = 500;
        result = "light unavailable";
        console_printf("【OneNET】灯控写入失败，保留上次成功的亮度。\r\n");
    } else {
        code = 200;
        result = "success";
        session->next_report_ms = 0;
        console_printf("【OneNET】灯带亮度已设为 %d%%。\r\n", light_driver_get_brightness());
    }

    // id 已由协议层限制为纯数字，不能将未经校验的外部字符串直接拼入 JSON。
    char reply[128];
    int len = snprintf(reply, sizeof(reply), "{\"id\":\"%s\",\"code\":%d,\"msg\":\"%s\"}",
                       message->id, code, result);
    if (len < 0 || (size_t)len >= sizeof(reply) ||
        esp_mqtt_client_publish(client, TOPIC_SET_REPLY, reply, len, 0, 0) < 0) {
        console_printf("【OneNET】调光结果应答发送失败。\r\n");
    }
}

/** @brief 按接收顺序处理连接、订阅和物模型事件，调光与周期上报始终由同一任务串行执行。 */
static void handle_event(esp_mqtt_client_handle_t client, cloud_session_t *session,
                         const cloud_event_t *event, int64_t now)
{
    switch (event->type) {
    case CLOUD_CONNECTED:
        *session = (cloud_session_t){
            .connected = true,
            .set_subscription = -1,
            .reply_subscription = -1,
            .last_reply_id = s_report_id,
        };
        console_printf("【OneNET】MQTT 已连接，正在订阅调光和上报回执。\r\n");
        break;
    case CLOUD_DISCONNECTED:
        if (session->connected) {
            console_printf("【OneNET】MQTT 已断开，将自动重连，灯带亮度保持不变。\r\n");
        }
        session->connected = false;
        break;
    case CLOUD_SUBSCRIBED:
        if (event->subscription_id == session->set_subscription) {
            session->set_subscription = 0;
        }
        if (event->subscription_id == session->reply_subscription) {
            session->reply_subscription = 0;
        }
        break;
    case CLOUD_SET:
    case CLOUD_POST_REPLY: {
        onenet_message_t message;
        if (!session->connected || !wifi_manager_wait_for_ip(0)) {
            break;
        }
        if (!onenet_decode_message(event->payload, &message)) {
            console_printf("【OneNET】消息格式或请求号无效，已忽略。\r\n");
        } else if (event->type == CLOUD_SET) {
            set_brightness(client, session, &message);
        } else {
            record_reply(session, &message, now);
        }
        break;
    }
    }
}

/** @brief 等待首次联网后启动客户端，平时阻塞等待下行事件或下一次订阅、上报到期。 */
void onenet_mqtt_task(void *arg)
{
    (void)arg;
    if (!CONFIG_APP_ONENET_BROKER_URI[0] || !CONFIG_APP_ONENET_PRODUCT_ID[0] ||
        !CONFIG_APP_ONENET_DEVICE_NAME[0] || !CONFIG_APP_ONENET_TOKEN[0]) {
        console_printf("【OneNET】设备配置不完整，已跳过 MQTT。\r\n");
        vTaskDelete(NULL);
        return;
    }
    if (!wifi_manager_wait_for_ip(portMAX_DELAY)) {
        vTaskDelete(NULL);
        return;
    }

    QueueHandle_t inbox = xQueueCreate(8, sizeof(cloud_event_t));
    esp_mqtt_client_handle_t client = inbox ? start_client(inbox) : NULL;
    if (!client) {
        if (inbox) {
            vQueueDelete(inbox);
        }
        console_printf("【OneNET】客户端启动失败，本地功能继续运行。\r\n");
        vTaskDelete(NULL);
        return;
    }

    cloud_session_t session = {0};
    TickType_t wait = portMAX_DELAY;
    for (;;) {
        cloud_event_t event;
        bool received = xQueueReceive(inbox, &event, wait) == pdPASS;
        int64_t now = esp_timer_get_time() / 1000;
        if (received) {
            handle_event(client, &session, &event, now);
        }
        if (!session.connected) {
            wait = portMAX_DELAY;
            continue;
        }
        if (!wifi_manager_wait_for_ip(0)) {
            wait = pdMS_TO_TICKS(APP_MQTT_REPORT_MS);
            continue;
        }

        // 收到两条订阅确认时 next_report_ms 仍为 0，首次连接和重连都会立即上报。
        bool subscribing = session.set_subscription != 0 || session.reply_subscription != 0;
        if (subscribing && now >= session.next_subscribe_ms) {
            subscribe_pending(client, &session, now);
        } else if (!subscribing && now >= session.next_report_ms) {
            send_report(client, &session, now);
        }
        // 使用单调时钟扣除本轮网络写入耗时，避免对时跳变和持续下行消息推迟上报。
        int64_t deadline = subscribing ? session.next_subscribe_ms : session.next_report_ms;
        int64_t remaining = deadline - esp_timer_get_time() / 1000;
        wait = remaining > 0 ? pdMS_TO_TICKS(remaining - 1) + 1 : 0;
    }
}
