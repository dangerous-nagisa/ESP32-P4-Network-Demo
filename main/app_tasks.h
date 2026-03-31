#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/ringbuf.h"
#include "freertos/semphr.h"

/**
 * @brief Placeholder payload for the Aggregator -> Algo queue.
 *
 * Replace this with the real aggregated data structure later.
 * For now it only reserves queue item size.
 */
typedef struct {
    uint8_t reserved[64];
} app_aggregator_algo_msg_t;

/**
 * @brief Placeholder payload for the Algo -> MQTT queue.
 *
 * Replace this with the real publish payload later.
 * For now it only reserves queue item size.
 */
typedef struct {
    uint8_t reserved[64];
} app_algo_mqtt_msg_t;

/**
 * @brief Ring buffer written by Task_UDP_Recv and read by Task_Aggregator.
 */
extern RingbufHandle_t g_udp_to_aggregator_ringbuf;

/**
 * @brief Placeholder queue written by Task_Aggregator and read by Task_Algo_Engine.
 */
extern QueueHandle_t g_aggregator_to_algo_queue;

/**
 * @brief Placeholder mutex protecting future Algo <-> UI shadow store access.
 */
extern SemaphoreHandle_t g_algo_ui_shadow_mutex;

/**
 * @brief Placeholder queue written by Task_Algo_Engine and read by Task_MQTT_Pub.
 */
extern QueueHandle_t g_algo_to_mqtt_queue;

/**
 * @brief Create application task skeletons and IPC placeholders.
 */
void app_tasks_create(void);

#ifdef __cplusplus
}
#endif
