#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/ringbuf.h"
#include "freertos/semphr.h"

#include "smartkeep_packet.h"

/* =========================================================================
 * IPC 消息类型
 * ========================================================================= */

/**
 * @brief Aggregator -> Algo 队列消息
 *
 * 已聚合的 50Hz 数据帧 + 各节点最新状态。
 */
typedef struct {
    mqtt_data_frame_t data_frame;                      // 待发布的聚合数据帧
    node_packet_t     latest[SMARTKEEP_NODE_MAX];      // 各节点最新原始包 (Algo 用于事件检测)
    bool              node_valid[SMARTKEEP_NODE_MAX];  // 节点数据是否有效 (2s 超时)
} app_aggregator_algo_msg_t;

/**
 * @brief Algo -> MQTT 队列消息
 *
 * 可携带任一类帧 (data / event / status)。
 */
typedef struct {
    uint8_t  frame_type;                    // FRAME_TYPE_DATA / EVENT / STATUS
    char     topic[48];                     // MQTT topic 字符串
    union {
        mqtt_data_frame_t   data;           // 122B (3 nodes)
        mqtt_event_frame_t  event;          // 42B
        mqtt_status_frame_t status;         // 19B (3 nodes)
    } payload;
    uint16_t payload_len;                   // 实际载荷长度
} app_algo_mqtt_msg_t;

/* =========================================================================
 * 会话管理
 * ========================================================================= */

/**
 * @brief 全局会话状态 (由 Algo 任务维护)
 */
typedef struct {
    uint16_t session_id;        // 当前评估会话 ID
    uint8_t  task_id;           // 当前任务类型 (TASK_xxx)
    uint16_t data_frame_seq;    // 数据帧序号
    uint16_t event_frame_seq;   // 事件帧序号
    char     device_id[8];      // P4 MAC 后3字节十六进制 "a1b2c3\0"
} app_session_t;

extern app_session_t g_session;

/* =========================================================================
 * IPC 全局对象
 * ========================================================================= */

/** Ring buffer: Task_UDP_Recv -> Task_Aggregator (node_packet_t) */
extern RingbufHandle_t g_udp_to_aggregator_ringbuf;

/** Queue: Task_Aggregator -> Task_Algo_Engine */
extern QueueHandle_t g_aggregator_to_algo_queue;

/** Mutex: Algo <-> UI shadow store */
extern SemaphoreHandle_t g_algo_ui_shadow_mutex;

/** Queue: Task_Algo_Engine -> Task_MQTT_Pub */
extern QueueHandle_t g_algo_to_mqtt_queue;

/* =========================================================================
 * API
 * ========================================================================= */

/**
 * @brief Create application tasks and IPC objects.
 */
void app_tasks_create(void);

#ifdef __cplusplus
}
#endif
