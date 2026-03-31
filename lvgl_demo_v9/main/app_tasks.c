#include "app_tasks.h"

#include <assert.h>
#include <stdbool.h>

#include "esp_log.h"
#include "freertos/task.h"

#define APP_TASK_UDP_RECV_STACK_SIZE          4096
#define APP_TASK_UDP_RECV_PRIORITY            24
#define APP_TASK_UDP_RECV_CORE_ID             0

#define APP_TASK_AGGREGATOR_STACK_SIZE        4096
#define APP_TASK_AGGREGATOR_PRIORITY          20
#define APP_TASK_AGGREGATOR_CORE_ID           0

#define APP_TASK_ALGO_ENGINE_STACK_SIZE       10240
#define APP_TASK_ALGO_ENGINE_PRIORITY         16
#define APP_TASK_ALGO_ENGINE_CORE_ID          1

#define APP_TASK_LVGL_HANDLER_STACK_SIZE      20480
#define APP_TASK_LVGL_HANDLER_PRIORITY        12
#define APP_TASK_LVGL_HANDLER_CORE_ID         1

#define APP_TASK_MQTT_PUB_STACK_SIZE          4096
#define APP_TASK_MQTT_PUB_PRIORITY            8
#define APP_TASK_MQTT_PUB_CORE_ID             0

#define APP_TASK_SYS_MONITOR_STACK_SIZE       3072
#define APP_TASK_SYS_MONITOR_PRIORITY         4
#define APP_TASK_SYS_MONITOR_CORE_ID          0

#define UDP_TO_AGGREGATOR_RINGBUF_SIZE        2048
#define AGGREGATOR_TO_ALGO_QUEUE_LENGTH       8
#define ALGO_TO_MQTT_QUEUE_LENGTH             8

static const char *TAG = "app_tasks";

RingbufHandle_t g_udp_to_aggregator_ringbuf = NULL;
QueueHandle_t g_aggregator_to_algo_queue = NULL;
SemaphoreHandle_t g_algo_ui_shadow_mutex = NULL;
QueueHandle_t g_algo_to_mqtt_queue = NULL;

static bool s_app_tasks_created = false;

static void Task_UDP_Recv(void *pvParameters)
{
    (void)pvParameters;

    ESP_LOGI(TAG, "Task_UDP_Recv skeleton started");

    for (;;) {
        /* Placeholder for future UDP receive logic. */
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static void Task_Aggregator(void *pvParameters)
{
    (void)pvParameters;

    ESP_LOGI(TAG, "Task_Aggregator skeleton started");

    for (;;) {
        /* Placeholder for future aggregation from UDP ring buffer to Algo queue. */
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static void Task_Algo_Engine(void *pvParameters)
{
    (void)pvParameters;

    ESP_LOGI(TAG, "Task_Algo_Engine skeleton started");

    for (;;) {
        /* Placeholder for future algorithm processing and result fan-out. */
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static void Task_LVGL_Handler(void *pvParameters)
{
    (void)pvParameters;

    ESP_LOGI(TAG, "Task_LVGL_Handler skeleton started");

    for (;;) {
        /*
         * Skeleton only.
         * The actual LVGL handler is already managed by esp_lv_adapter,
         * so this task must not call lv_timer_handler() directly.
         */
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static void Task_MQTT_Pub(void *pvParameters)
{
    (void)pvParameters;

    ESP_LOGI(TAG, "Task_MQTT_Pub skeleton started");

    for (;;) {
        /* Placeholder for future MQTT publish logic. */
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static void Task_Sys_Monitor(void *pvParameters)
{
    (void)pvParameters;

    ESP_LOGI(TAG, "Task_Sys_Monitor skeleton started");

    for (;;) {
        /* Placeholder for future system health monitoring. */
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void app_tasks_create_ipc_objects(void)
{
    /* Reserve a packet-like ring buffer for future UDP ingress. */
    g_udp_to_aggregator_ringbuf = xRingbufferCreate(
        UDP_TO_AGGREGATOR_RINGBUF_SIZE, RINGBUF_TYPE_NOSPLIT);
    assert(g_udp_to_aggregator_ringbuf != NULL);

    /* Reserve the Aggregator -> Algo queue with placeholder item type. */
    g_aggregator_to_algo_queue = xQueueCreate(
        AGGREGATOR_TO_ALGO_QUEUE_LENGTH, sizeof(app_aggregator_algo_msg_t));
    assert(g_aggregator_to_algo_queue != NULL);

    /* Reserve mutex protection for a future UI shadow store. */
    g_algo_ui_shadow_mutex = xSemaphoreCreateMutex();
    assert(g_algo_ui_shadow_mutex != NULL);

    /* Reserve the Algo -> MQTT queue with placeholder item type. */
    g_algo_to_mqtt_queue = xQueueCreate(
        ALGO_TO_MQTT_QUEUE_LENGTH, sizeof(app_algo_mqtt_msg_t));
    assert(g_algo_to_mqtt_queue != NULL);
}

static void app_tasks_create_workers(void)
{
    BaseType_t ret;

    ret = xTaskCreatePinnedToCore(
        Task_UDP_Recv,
        "Task_UDP_Recv",
        APP_TASK_UDP_RECV_STACK_SIZE,
        NULL,
        APP_TASK_UDP_RECV_PRIORITY,
        NULL,
        APP_TASK_UDP_RECV_CORE_ID);
    assert(ret == pdPASS);

    ret = xTaskCreatePinnedToCore(
        Task_Aggregator,
        "Task_Aggregator",
        APP_TASK_AGGREGATOR_STACK_SIZE,
        NULL,
        APP_TASK_AGGREGATOR_PRIORITY,
        NULL,
        APP_TASK_AGGREGATOR_CORE_ID);
    assert(ret == pdPASS);

    ret = xTaskCreatePinnedToCore(
        Task_Algo_Engine,
        "Task_Algo_Engine",
        APP_TASK_ALGO_ENGINE_STACK_SIZE,
        NULL,
        APP_TASK_ALGO_ENGINE_PRIORITY,
        NULL,
        APP_TASK_ALGO_ENGINE_CORE_ID);
    assert(ret == pdPASS);

    ret = xTaskCreatePinnedToCore(
        Task_LVGL_Handler,
        "Task_LVGL_Handler",
        APP_TASK_LVGL_HANDLER_STACK_SIZE,
        NULL,
        APP_TASK_LVGL_HANDLER_PRIORITY,
        NULL,
        APP_TASK_LVGL_HANDLER_CORE_ID);
    assert(ret == pdPASS);

    ret = xTaskCreatePinnedToCore(
        Task_MQTT_Pub,
        "Task_MQTT_Pub",
        APP_TASK_MQTT_PUB_STACK_SIZE,
        NULL,
        APP_TASK_MQTT_PUB_PRIORITY,
        NULL,
        APP_TASK_MQTT_PUB_CORE_ID);
    assert(ret == pdPASS);

    ret = xTaskCreatePinnedToCore(
        Task_Sys_Monitor,
        "Task_Sys_Monitor",
        APP_TASK_SYS_MONITOR_STACK_SIZE,
        NULL,
        APP_TASK_SYS_MONITOR_PRIORITY,
        NULL,
        APP_TASK_SYS_MONITOR_CORE_ID);
    assert(ret == pdPASS);
}

void app_tasks_create(void)
{
    if (s_app_tasks_created) {
        ESP_LOGW(TAG, "app_tasks_create() already called, skip duplicated creation");
        return;
    }

    app_tasks_create_ipc_objects();
    app_tasks_create_workers();

    s_app_tasks_created = true;
    ESP_LOGI(TAG, "application task skeletons and IPC placeholders created");
}
