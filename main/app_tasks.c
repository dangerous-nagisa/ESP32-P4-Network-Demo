#include "app_tasks.h"

#include <assert.h>
#include <stdbool.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_mac.h"
#include "freertos/task.h"
#include "app_tasks_network.h"

/* =========================================================================
 * 任务参数
 * ========================================================================= */

#define APP_TASK_AGGREGATOR_STACK_SIZE        4096
#define APP_TASK_AGGREGATOR_PRIORITY          20
#define APP_TASK_AGGREGATOR_CORE_ID           0

#define APP_TASK_ALGO_ENGINE_STACK_SIZE       10240
#define APP_TASK_ALGO_ENGINE_PRIORITY         16
#define APP_TASK_ALGO_ENGINE_CORE_ID          1

/* LVGL Handler 任务已禁用 */
// #define APP_TASK_LVGL_HANDLER_STACK_SIZE      20480
// #define APP_TASK_LVGL_HANDLER_PRIORITY        12
// #define APP_TASK_LVGL_HANDLER_CORE_ID         1

#define APP_TASK_SYS_MONITOR_STACK_SIZE       3072
#define APP_TASK_SYS_MONITOR_PRIORITY         4
#define APP_TASK_SYS_MONITOR_CORE_ID          0

/* IPC 尺寸 */
#define UDP_TO_AGGREGATOR_RINGBUF_SIZE        4096   // ~90 个 node_packet_t
#define AGGREGATOR_TO_ALGO_QUEUE_LENGTH       4
#define ALGO_TO_MQTT_QUEUE_LENGTH             64   /* 增大队列深度，避免 50Hz 丢包 */

/* 聚合参数 */
#define AGGREGATOR_PERIOD_MS                  20     // 50 Hz 聚合周期
#define NODE_TIMEOUT_MS                       2000   // 节点离线超时

static const char *TAG = "app_tasks";

/* =========================================================================
 * 全局 IPC 对象
 * ========================================================================= */

RingbufHandle_t  g_udp_to_aggregator_ringbuf = NULL;
QueueHandle_t    g_aggregator_to_algo_queue  = NULL;
SemaphoreHandle_t g_algo_ui_shadow_mutex     = NULL;
QueueHandle_t    g_algo_to_mqtt_queue        = NULL;

/* 全局会话 */
app_session_t g_session = {
    .session_id      = 1,
    .task_id         = TASK_IDLE,
    .data_frame_seq  = 0,
    .event_frame_seq = 0,
    .device_id       = {0},
};

static bool s_app_tasks_created = false;

/* =========================================================================
 * 辅助: 初始化 device_id (MAC 后3字节)
 * ========================================================================= */

static void init_device_id(void)
{
    uint8_t mac[6] = {0};
    /* P4 使用 esp_wifi_remote, ESP_MAC_WIFI_STA 不可用, 改用 base MAC */
    esp_err_t ret = esp_read_mac(mac, ESP_MAC_BASE);
    if (ret != ESP_OK || (mac[3] == 0 && mac[4] == 0 && mac[5] == 0)) {
        /* 兜底: 用 efuse 工厂 MAC */
        esp_efuse_mac_get_default(mac);
    }
    snprintf(g_session.device_id, sizeof(g_session.device_id),
             "%02x%02x%02x", mac[3], mac[4], mac[5]);
    ESP_LOGI(TAG, "device_id = %s", g_session.device_id);
}

/* =========================================================================
 * Task_Aggregator
 *
 * 从 ring buffer 收集所有节点最新数据，每 20ms 打包一帧。
 * ========================================================================= */

static void Task_Aggregator(void *pvParameters)
{
    (void)pvParameters;
    ESP_LOGI(TAG, "Task_Aggregator started");

    /* 每个节点的最新数据缓存 */
    node_packet_t latest[SMARTKEEP_NODE_MAX] = {0};
    int64_t       last_recv_us[SMARTKEEP_NODE_MAX] = {0};
    TickType_t    wake = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(AGGREGATOR_PERIOD_MS));

        /* --- 从 ring buffer 取出所有可用包 --- */
        size_t item_size = 0;
        int recv_cnt = 0;
        for (;;) {
            void *item = xRingbufferReceive(g_udp_to_aggregator_ringbuf,
                                            &item_size, 0);
            if (item == NULL) break;

            recv_cnt++;
            if (item_size == sizeof(node_packet_t)) {
                const node_packet_t *pkt = (const node_packet_t *)item;
                uint8_t idx = pkt->node_id - 1;
                if (idx < SMARTKEEP_NODE_MAX) {
                    memcpy(&latest[idx], pkt, sizeof(node_packet_t));
                    last_recv_us[idx] = esp_timer_get_time();
                    ESP_LOGD(TAG, "AGG: recv node=%d seq=%d ax=%d ay=%d az=%d",
                             pkt->node_id, pkt->seq,
                             pkt->accel[0], pkt->accel[1], pkt->accel[2]);
                } else {
                    ESP_LOGW(TAG, "AGG: node_id=%d out of range!", pkt->node_id);
                }
            }
            vRingbufferReturnItem(g_udp_to_aggregator_ringbuf, item);
        }

        if (recv_cnt > 0) {
            ESP_LOGD(TAG, "AGG: rx %d packets from ringbuf", recv_cnt);
        }

        /* --- 构建聚合消息 --- */
        app_aggregator_algo_msg_t msg = {0};
        int64_t now_us = esp_timer_get_time();
        uint32_t now_ms = (uint32_t)(now_us / 1000);

        msg.data_frame.frame_type = FRAME_TYPE_DATA;
        msg.data_frame.frame_ts   = now_ms;
        msg.data_frame.session_id = g_session.session_id;
        msg.data_frame.task_id    = g_session.task_id;

        uint8_t mask = 0;
        uint8_t valid_nodes = 0;
        for (int i = 0; i < SMARTKEEP_NODE_MAX; i++) {
            bool valid = (last_recv_us[i] > 0) &&
                         ((now_us - last_recv_us[i]) < (NODE_TIMEOUT_MS * 1000LL));
            msg.node_valid[i] = valid;

            if (valid) {
                valid_nodes++;
                mask |= (1 << i);
                memcpy(&msg.latest[i], &latest[i], sizeof(node_packet_t));

                /* 填充 node_data_t */
                node_data_t *nd = &msg.data_frame.nodes[i];
                memcpy(nd->euler, latest[i].euler, sizeof(nd->euler));
                memcpy(nd->accel, latest[i].accel, sizeof(nd->accel));
                nd->gyro_norm = latest[i].gyro_norm;
                nd->jerk      = latest[i].jerk;
                nd->step_flag = latest[i].step_flag;
                nd->rssi      = 0;  // TODO: C3 暂未上报 RSSI
                nd->seq       = latest[i].seq;

                ESP_LOGD(TAG, "AGG: node[%d] valid, ts_diff=%lldms",
                         i + 1, (now_us - last_recv_us[i]) / 1000);
            } else if (last_recv_us[i] > 0) {
                ESP_LOGD(TAG, "AGG: node[%d] TIMEOUT, ts_diff=%lldms",
                         i + 1, (now_us - last_recv_us[i]) / 1000);
            }
        }
        msg.data_frame.node_mask = mask;

        /* 只有至少一个节点在线才发送 */
        if (mask != 0) {
            ESP_LOGD(TAG, "AGG: sending frame, mask=0x%02x (%d nodes valid), ts=%u",
                     mask, valid_nodes, now_ms);
            xQueueOverwrite(g_aggregator_to_algo_queue, &msg);
        } else {
            ESP_LOGD(TAG, "AGG: no valid nodes, skipped");
        }
    }
}

/* =========================================================================
 * Task_Algo_Engine
 *
 * 当前阶段: 透传数据帧 + 转发步态事件帧。
 * 未来可在此添加: 坐站检测、TUG 分段、平衡评估等算法。
 * ========================================================================= */

static void build_topic(char *buf, size_t bufsz, const char *type)
{
    snprintf(buf, bufsz, "smartkeep/%s/%04x/%s",
             g_session.device_id, g_session.session_id, type);
}

static void Task_Algo_Engine(void *pvParameters)
{
    (void)pvParameters;
    ESP_LOGI(TAG, "Task_Algo_Engine started");

    app_aggregator_algo_msg_t agg_msg;

    /* 状态帧定时 */
    int64_t last_status_us = 0;
    const int64_t STATUS_INTERVAL_US = 1000000; // 1 Hz

    for (;;) {
        if (xQueueReceive(g_aggregator_to_algo_queue, &agg_msg,
                          pdMS_TO_TICKS(100)) != pdTRUE) {
            /* 即使没数据也检查是否该发状态帧 */
            goto check_status;
        }

        /* 收到数据帧，打印调试信息 */
        ESP_LOGD(TAG, "ALGO: rx data frame, mask=0x%02x, task=%d, session=%04x",
                 agg_msg.data_frame.node_mask,
                 agg_msg.data_frame.task_id,
                 agg_msg.data_frame.session_id);

        /* --- 1. 数据帧 → MQTT --- */
        {
            app_algo_mqtt_msg_t mqtt_msg = {0};
            mqtt_msg.frame_type = FRAME_TYPE_DATA;
            build_topic(mqtt_msg.topic, sizeof(mqtt_msg.topic), "data");

            /* 分配序号 + CRC-16 */
            agg_msg.data_frame.frame_seq = g_session.data_frame_seq++;
            agg_msg.data_frame.crc16 = smartkeep_crc16(
                (const uint8_t *)&agg_msg.data_frame,
                offsetof(mqtt_data_frame_t, crc16));

            memcpy(&mqtt_msg.payload.data, &agg_msg.data_frame,
                   sizeof(mqtt_data_frame_t));
            mqtt_msg.payload_len = sizeof(mqtt_data_frame_t);

            xQueueSend(g_algo_to_mqtt_queue, &mqtt_msg, 0);
        }

        /* --- 2. 事件帧: 检测步态事件 (暂时禁用) --- */
#if 0
        for (int i = 0; i < SMARTKEEP_NODE_MAX; i++) {
            if (!agg_msg.node_valid[i]) continue;

            const node_packet_t *pkt = &agg_msg.latest[i];
            if (pkt->step_flag == STEP_NONE) continue;

            /* 生成事件帧 */
            app_algo_mqtt_msg_t evt_msg = {0};
            evt_msg.frame_type = FRAME_TYPE_EVENT;
            build_topic(evt_msg.topic, sizeof(evt_msg.topic), "event");

            mqtt_event_frame_t *ef = &evt_msg.payload.event;
            ef->frame_type = FRAME_TYPE_EVENT;
            ef->node_id    = pkt->node_id;
            ef->frame_seq  = g_session.event_frame_seq++;
            ef->event_ts   = pkt->timestamp;
            ef->session_id = g_session.session_id;
            ef->task_id    = g_session.task_id;

            if (pkt->step_flag == STEP_HEEL_STRIKE) {
                ef->event_type  = EVT_STEP_ON;
                ef->event_value = pkt->jerk;
            } else {
                ef->event_type  = EVT_STEP_OFF;
                ef->event_value = pkt->gyro_norm;
            }

            memcpy(ef->euler_snap, pkt->euler, sizeof(ef->euler_snap));
            memcpy(ef->accel_snap, pkt->accel, sizeof(ef->accel_snap));

            ef->crc8 = smartkeep_crc8((const uint8_t *)ef,
                                       offsetof(mqtt_event_frame_t, crc8));

            evt_msg.payload_len = sizeof(mqtt_event_frame_t);
            xQueueSend(g_algo_to_mqtt_queue, &evt_msg, 0);
        }
#endif

    check_status:
        /* --- 3. 状态帧: 1 Hz (暂时禁用) --- */
#if 0
        {
            int64_t now_us = esp_timer_get_time();
            if ((now_us - last_status_us) >= STATUS_INTERVAL_US) {
                last_status_us = now_us;

                app_algo_mqtt_msg_t st_msg = {0};
                st_msg.frame_type = FRAME_TYPE_STATUS;

                /* 状态帧 topic 不含 session_id */
                snprintf(st_msg.topic, sizeof(st_msg.topic),
                         "smartkeep/%s/status", g_session.device_id);

                mqtt_status_frame_t *sf = &st_msg.payload.status;
                sf->frame_type       = FRAME_TYPE_STATUS;
                sf->session_id       = g_session.session_id;
                sf->uptime_s         = (uint32_t)(now_us / 1000000);
                sf->task_id          = g_session.task_id;

                /* 收集各节点状态 */
                uint8_t online_mask = 0;
                for (int i = 0; i < SMARTKEEP_NODE_MAX; i++) {
                    if (agg_msg.node_valid[i]) {
                        online_mask |= (1 << i);
                        sf->battery[i] = agg_msg.latest[i].battery;
                        sf->rssi[i]    = 0; // TODO
                    }
                }
                sf->node_mask_online = online_mask;

                sf->crc8 = smartkeep_crc8((const uint8_t *)sf,
                                           offsetof(mqtt_status_frame_t, crc8));

                st_msg.payload_len = sizeof(mqtt_status_frame_t);
                xQueueSend(g_algo_to_mqtt_queue, &st_msg, 0);
            }
        }
#endif
    }
}

/* =========================================================================
 * Task_LVGL_Handler (已禁用)
 * ========================================================================= */
#if 0
static void Task_LVGL_Handler(void *pvParameters)
{
    (void)pvParameters;
    ESP_LOGI(TAG, "Task_LVGL_Handler skeleton started");

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
#endif

/* =========================================================================
 * Task_Sys_Monitor (占位)
 * ========================================================================= */

static void Task_Sys_Monitor(void *pvParameters)
{
    (void)pvParameters;
    ESP_LOGI(TAG, "Task_Sys_Monitor started");

    for (;;) {
        ESP_LOGI(TAG, "heap free=%lu, min=%lu",
                 (unsigned long)esp_get_free_heap_size(),
                 (unsigned long)esp_get_minimum_free_heap_size());
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}

/* =========================================================================
 * IPC 创建 + 任务启动
 * ========================================================================= */

static void app_tasks_create_ipc_objects(void)
{
    g_udp_to_aggregator_ringbuf = xRingbufferCreate(
        UDP_TO_AGGREGATOR_RINGBUF_SIZE, RINGBUF_TYPE_NOSPLIT);
    assert(g_udp_to_aggregator_ringbuf != NULL);

    /* 用 xQueueOverwrite 所以 length=1 */
    g_aggregator_to_algo_queue = xQueueCreate(
        1, sizeof(app_aggregator_algo_msg_t));
    assert(g_aggregator_to_algo_queue != NULL);

    g_algo_ui_shadow_mutex = xSemaphoreCreateMutex();
    assert(g_algo_ui_shadow_mutex != NULL);

    g_algo_to_mqtt_queue = xQueueCreate(
        ALGO_TO_MQTT_QUEUE_LENGTH, sizeof(app_algo_mqtt_msg_t));
    assert(g_algo_to_mqtt_queue != NULL);
}

static void app_tasks_create_workers(void)
{
    BaseType_t ret;

    ret = xTaskCreatePinnedToCore(Task_Aggregator, "Aggregator",
        APP_TASK_AGGREGATOR_STACK_SIZE, NULL,
        APP_TASK_AGGREGATOR_PRIORITY, NULL, APP_TASK_AGGREGATOR_CORE_ID);
    assert(ret == pdPASS);

    ret = xTaskCreatePinnedToCore(Task_Algo_Engine, "AlgoEngine",
        APP_TASK_ALGO_ENGINE_STACK_SIZE, NULL,
        APP_TASK_ALGO_ENGINE_PRIORITY, NULL, APP_TASK_ALGO_ENGINE_CORE_ID);
    assert(ret == pdPASS);

    /* LVGL Handler 任务已禁用 */
    // ret = xTaskCreatePinnedToCore(Task_LVGL_Handler, "LVGL_Handler",
    //     APP_TASK_LVGL_HANDLER_STACK_SIZE, NULL,
    //     APP_TASK_LVGL_HANDLER_PRIORITY, NULL, APP_TASK_LVGL_HANDLER_CORE_ID);
    // assert(ret == pdPASS);

    ret = xTaskCreatePinnedToCore(Task_Sys_Monitor, "SysMonitor",
        APP_TASK_SYS_MONITOR_STACK_SIZE, NULL,
        APP_TASK_SYS_MONITOR_PRIORITY, NULL, APP_TASK_SYS_MONITOR_CORE_ID);
    assert(ret == pdPASS);
}

void app_tasks_create(void)
{
    if (s_app_tasks_created) {
        ESP_LOGW(TAG, "app_tasks_create() already called, skip");
        return;
    }

    init_device_id();
    app_tasks_create_ipc_objects();
    app_tasks_create_workers();
    app_network_tasks_create();

    s_app_tasks_created = true;
    ESP_LOGI(TAG, "all tasks and IPC created");
}
