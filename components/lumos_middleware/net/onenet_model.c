#include "onenet_model.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include "cJSON.h"

/** @brief 将本地的未知标记换成旧 App 能显示的无数据值，保留合法的零读数。 */
static int value_or(int value, int fallback)
{
    return value < 0 ? fallback : value;
}

/** @brief 按旧物模型的属性名组装一条消息，未确认有人时主动清除云端上一次的人体数据。 */
int onenet_encode_report(char *buffer, size_t capacity, uint32_t id,
                         const radar_snapshot_t *radar, int brightness)
{
    bool present = radar->online && radar->presence == 1;
    // 旧 App 将 0 分别解释为离床和深睡。未知时应发送模型中专门表示“无”的 2 和 3。
    int bed = present ? value_or(radar->bed_state, 2) : 2;
    int sleep = bed == 1 ? value_or(radar->sleep_state, 3) : 3;
    int breath = present ? value_or(radar->breath_state, 0) : 0;

    // 灯控启动失败不能冒充已成功关灯，其他九项仍正常上报。
    char light[48] = "";
    if (brightness >= 0) {
        snprintf(light, sizeof(light), ",\"brightness\":{\"value\":%d}", brightness);
    }

    // 全部字段都是已校验的整数。固定格式可避免每秒动态分配一棵 JSON 对象树。
    int length = snprintf(buffer, capacity,
        "{\"id\":\"%" PRIu32 "\",\"version\":\"1.0\",\"params\":{"
        "\"presence\":{\"value\":%d},"
        "\"motion\":{\"value\":%d},"
        "\"distance_cm\":{\"value\":%d},"
        "\"motion_level\":{\"value\":%d},"
        "\"breath_state\":{\"value\":%d},"
        "\"breath_rate\":{\"value\":%d},"
        "\"heart_rate\":{\"value\":%d},"
        "\"bed_state\":{\"value\":%d},"
        "\"sleep_state\":{\"value\":%d}%s}}",
        id, present, present ? value_or(radar->motion, 0) : 0,
        present ? value_or(radar->distance_cm, 0) : 0,
        present ? value_or(radar->motion_level, 0) : 0,
        breath, present && breath != 4 ? value_or(radar->breath_rate, 0) : 0,
        present ? value_or(radar->heart_rate, 0) : 0, bed, sleep, light);
    return length >= 0 && (size_t)length < capacity ? length : -1;
}

/** @brief 提取可安全原样回填的数字请求号，拒绝截断、负数和非整数。 */
static bool read_id(const cJSON *id, onenet_message_t *message)
{
    if (cJSON_IsString(id)) {
        size_t len = strlen(id->valuestring);
        if (len == 0 || len >= sizeof(message->id) ||
            strspn(id->valuestring, "0123456789") != len) {
            return false;
        }
        memcpy(message->id, id->valuestring, len + 1);
        return true;
    }
    // 兼容数字型 id，限制在 OneJSON 的 13 位数字范围内，避免浮点转换丢失精度。
    if (cJSON_IsNumber(id) && id->valuedouble >= 0 && id->valuedouble < 1e13 &&
        id->valuedouble == (uint64_t)id->valuedouble) {
        snprintf(message->id, sizeof(message->id), "%" PRIu64, (uint64_t)id->valuedouble);
        return true;
    }
    return false;
}

/** @brief 只允许单项亮度设置，兼容直接整数和带 value 的对象，拒绝小数、字符串或越界值。 */
static int read_brightness(const cJSON *params)
{
    if (!cJSON_IsObject(params) || !params->child || params->child->next) {
        return -1;
    }
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(params, "brightness");
    if (cJSON_IsObject(item)) {
        item = cJSON_GetObjectItemCaseSensitive(item, "value");
    }
    if (!cJSON_IsNumber(item) || item->valuedouble != item->valueint ||
        item->valueint < 0 || item->valueint > 100) {
        return -1;
    }
    return item->valueint;
}

/** @brief 提取 OneNET 请求号及业务字段，区分无法应答的坏报文和可以回复 400 的错误参数。 */
bool onenet_decode_message(const char *payload, onenet_message_t *message)
{
    // 此处仅接收浅层属性消息。提前限制容器总数，避免深层嵌套耗尽任务栈。
    int containers = 0;
    for (const char *p = payload; *p; ++p) {
        if ((*p == '{' || *p == '[') && ++containers > 8) {
            return false;
        }
    }
    if (strstr(payload, "\\u0000")) {
        return false;
    }
    cJSON *root = cJSON_ParseWithOpts(payload, NULL, true);
    bool valid = cJSON_IsObject(root) &&
                 read_id(cJSON_GetObjectItemCaseSensitive(root, "id"), message);
    if (valid) {
        message->brightness = read_brightness(cJSON_GetObjectItemCaseSensitive(root, "params"));
        const cJSON *code = cJSON_GetObjectItemCaseSensitive(root, "code");
        message->code = cJSON_IsNumber(code) && code->valuedouble == code->valueint
                        ? code->valueint : -1;
    }
    cJSON_Delete(root);
    return valid;
}
