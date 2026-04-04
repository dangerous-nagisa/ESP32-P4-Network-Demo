#include "app_tasks_network.h"

#include <assert.h>
#include <stdbool.h>
#include <string.h>

#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "esp_wifi.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "lwip/sockets.h"
#include "lwip/dns.h"
#include "mqtt_client.h"

#include "app_tasks.h"
#include "smartkeep_packet.h"

/* =========================================================================
 * WiFi 配置
 * ========================================================================= */

#define APP_WIFI_STA_SSID                     "djrs"
#define APP_WIFI_STA_PASSWORD                 "2661760820"
#define APP_WIFI_STA_MAX_RETRY                5
#define APP_WIFI_STA_CONNECT_TIMEOUT_MS       30000

/* =========================================================================
 * 任务参数
 * ========================================================================= */

#define APP_TASK_UDP_RECV_STACK_SIZE          4096
#define APP_TASK_UDP_RECV_PRIORITY            24
#define APP_TASK_UDP_RECV_CORE_ID             0

#define APP_TASK_MQTT_PUB_STACK_SIZE          8192
#define APP_TASK_MQTT_PUB_PRIORITY            22    // 提高优先级，仅次于 UDP_Recv
#define APP_TASK_MQTT_PUB_CORE_ID             1    // 迁到 Core1，与 UDP/Aggregator 隔离

/* =========================================================================
 * MQTT 配置
 * ========================================================================= */

#define MQTT_BROKER_URI     "mqtts://o1bc1a32.ala.cn-hangzhou.emqxsl.cn:8883"
#define MQTT_USERNAME       "djrs"
#define MQTT_PASSWORD       "111111"
#define MQTT_CLIENT_ID_PFX  "P4_Main_"   // 后面拼接 device_id

static const char *s_emqx_ca_cert =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIDjjCCAnagAwIBAgIQAzrx5qcRqaC7KGSxHQn65TANBgkqhkiG9w0BAQsFADBh\n"
    "MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3\n"
    "d3cuZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBH\n"
    "MjAeFw0xMzA4MDExMjAwMDBaFw0zODAxMTUxMjAwMDBaMGExCzAJBgNVBAYTAlVT\n"
    "MRUwEwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5j\n"
    "b20xIDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IEcyMIIBIjANBgkqhkiG\n"
    "9w0BAQEFAAOCAQ8AMIIBCgKCAQEAuzfNNNx7a8myaJCtSnX/RrohCgiN9RlUyfuI\n"
    "2/Ou8jqJkTx65qsGGmvPrC3oXgkkRLpimn7Wo6h+4FR1IAWsULecYxpsMNzaHxmx\n"
    "1x7e/dfgy5SDN67sH0NO3Xss0r0upS/kqbitOtSZpLYl6ZtrAGCSYP9PIUkY92eQ\n"
    "q2EGnI/yuum06ZIya7XzV+hdG82MHauVBJVJ8zUtluNJbd134/tJS7SsVQepj5Wz\n"
    "tCO7TG1F8PapspUwtP1MVYwnSlcUfIKdzXOS0xZKBgyMUNGPHgm+F6HmIcr9g+UQ\n"
    "vIOlCsRnKPZzFBQ9RnbDhxSJITRNrw9FDKZJobq7nMWxM4MphQIDAQABo0IwQDAP\n"
    "BgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIBhjAdBgNVHQ4EFgQUTiJUIBiV\n"
    "5uNu5g/6+rkS7QYXjzkwDQYJKoZIhvcNAQELBQADggEBAGBnKJRvDkhj6zHd6mcY\n"
    "1Yl9PMWLSn/pvtsrF9+wX3N3KjITOYFnQoQj8kVnNeyIv/iPsGEMNKSuIEyExtv4\n"
    "NeF22d+mQrvHRAiGfzZ0JFrabA0UWTW98kndth/Jsw1HKj2ZL7tcu7XUIOGZX1NG\n"
    "Fdtom/DzMNU+MeKNhJ7jitralj41E6Vf8PlwUHBHQRFXGU7Aj64GxJUTFy8bJZ91\n"
    "8rGOmaFvE7FBcf6IKshPECBV1/MUReXgRPTqh5Uykw7+U0b6LJ3/iyK5S9kJRaTe\n"
    "pLiaWN0bfVKfjllDiIGknibVb63dDcY3fe0Dkhvld1927jyNxF1WW6LZZm6zNTfl\n"
    "MrY=\n"
    "-----END CERTIFICATE-----\n";

/* =========================================================================
 * WiFi 内部状态
 * ========================================================================= */

#define APP_NETWORK_CONNECTED_BIT             BIT0
#define APP_NETWORK_FAIL_BIT                  BIT1

static const char *TAG = "app_network";

static EventGroupHandle_t s_wifi_event_group = NULL;
static esp_netif_t *s_wifi_sta_netif = NULL;
static esp_event_handler_instance_t s_wifi_any_id_handler;
static esp_event_handler_instance_t s_ip_got_ip_handler;
static bool s_wifi_stack_initialized = false;
static bool s_wifi_started = false;
static bool s_network_tasks_created = false;
static int s_wifi_retry_count = 0;

/* MQTT 客户端句柄 (Task_MQTT_Pub 使用) */
static esp_mqtt_client_handle_t s_mqtt_client = NULL;
static volatile bool s_mqtt_connected = false;
static uint8_t s_mqtt_reconnect_cnt = 0;

/* =========================================================================
 * Task_UDP_Recv — 接收 C3 节点 UDP 广播
 * ========================================================================= */

static void Task_UDP_Recv(void *pvParameters)
{
    (void)pvParameters;
    ESP_LOGI(TAG, "Task_UDP_Recv started");

    /* 创建 UDP socket */
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "UDP socket create failed: errno=%d", errno);
        vTaskDelete(NULL);
        return;
    }

    /* 绑定端口 */
    struct sockaddr_in bind_addr = {
        .sin_family      = AF_INET,
        .sin_port        = htons(SMARTKEEP_UDP_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(sock, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) < 0) {
        ESP_LOGE(TAG, "UDP bind port %d failed: errno=%d", SMARTKEEP_UDP_PORT, errno);
        close(sock);
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "UDP listening on :%d", SMARTKEEP_UDP_PORT);

    uint8_t rx_buf[64];
    struct sockaddr_in src_addr;
    socklen_t addr_len;
    uint32_t pkt_cnt = 0;
    uint32_t crc_err_cnt = 0;

    for (;;) {
        addr_len = sizeof(src_addr);
        int n = recvfrom(sock, rx_buf, sizeof(rx_buf), 0,
                         (struct sockaddr *)&src_addr, &addr_len);

        if (n != SMARTKEEP_PKT_SIZE) continue;

        /* CRC 校验 */
        const node_packet_t *pkt = (const node_packet_t *)rx_buf;
        if (!smartkeep_pkt_verify(pkt)) {
            crc_err_cnt++;
            if ((crc_err_cnt % 100) == 1) {
                ESP_LOGW(TAG, "CRC error count: %lu", (unsigned long)crc_err_cnt);
            }
            continue;
        }

        /* 有效包 → ring buffer */
        BaseType_t ok = xRingbufferSend(g_udp_to_aggregator_ringbuf,
                                         rx_buf, SMARTKEEP_PKT_SIZE,
                                         0); // 不等待
        if (ok != pdTRUE) {
            /* ring buffer 满，丢弃（正常，Aggregator 跟不上时偶尔发生） */
        }

        pkt_cnt++;
        if ((pkt_cnt % 500) == 0) {
            ESP_LOGI(TAG, "UDP rx: %lu pkts, CRC err: %lu",
                     (unsigned long)pkt_cnt, (unsigned long)crc_err_cnt);
        }
    }
}

/* =========================================================================
 * MQTT 事件处理
 * ========================================================================= */

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                                int32_t event_id, void *event_data)
{
    (void)handler_args;
    esp_mqtt_event_handle_t event = event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "MQTT connected to broker");
        s_mqtt_connected = true;
        break;

    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "MQTT disconnected");
        s_mqtt_connected = false;
        s_mqtt_reconnect_cnt++;
        break;

    case MQTT_EVENT_ERROR:
        ESP_LOGE(TAG, "MQTT error type=%d", event->error_handle->error_type);
        break;

    default:
        break;
    }
}

/* =========================================================================
 * Task_MQTT_Pub — 从队列取帧发布到 MQTT
 * ========================================================================= */

static void Task_MQTT_Pub(void *pvParameters)
{
    (void)pvParameters;
    ESP_LOGI(TAG, "Task_MQTT_Pub started, waiting for DNS to stabilize...");
    vTaskDelay(pdMS_TO_TICKS(3000));

    /* 构造唯一 client_id: "P4_Main_a1b2c3" */
    char client_id[24];
    snprintf(client_id, sizeof(client_id), "%s%s", MQTT_CLIENT_ID_PFX, g_session.device_id);

    /* 初始化 MQTT 客户端 (TLS + 用户名密码) */
    const esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri            = MQTT_BROKER_URI,
        .broker.verification.certificate = s_emqx_ca_cert,
        .credentials.username          = MQTT_USERNAME,
        .credentials.authentication.password = MQTT_PASSWORD,
        .credentials.client_id         = client_id,
        .session.keepalive             = 120,       // 120s, 给 TLS 留足余量
        .session.disable_clean_session = false,
        .buffer.size                   = 8192,      // 接收缓冲 8KB
        .buffer.out_size               = 8192,      // 发送缓冲 8KB (TLS 帧较大)
        .network.timeout_ms            = 10000,     // 网络超时 10s
        .task.stack_size               = 10240,     // MQTT 内部任务栈 (TLS 需要更多栈)
    };
    s_mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
    if (s_mqtt_client == NULL) {
        ESP_LOGE(TAG, "MQTT client init failed");
        vTaskDelete(NULL);
        return;
    }

    esp_mqtt_client_register_event(s_mqtt_client, ESP_EVENT_ANY_ID,
                                    mqtt_event_handler, NULL);
    esp_mqtt_client_start(s_mqtt_client);

    ESP_LOGI(TAG, "MQTT client started, broker=%s", MQTT_BROKER_URI);

    app_algo_mqtt_msg_t msg;

    for (;;) {
        if (xQueueReceive(g_algo_to_mqtt_queue, &msg, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        if (!s_mqtt_connected) {
            /* 未连接时丢弃，避免堆积 */
            continue;
        }

        /* 根据帧类型选择 QoS 和发布方式 */
        int qos;
        int store = 0; // esp_mqtt_client_enqueue 的 store 参数
        bool use_enqueue; // true=异步(enqueue), false=同步(publish)
        switch (msg.frame_type) {
        case FRAME_TYPE_DATA:
            qos = 0;          // 数据帧: QoS0, 50Hz 高频
            use_enqueue = true; // 异步发布，不阻塞任务
            break;
        case FRAME_TYPE_EVENT:
            qos = 1;          // 事件帧: QoS1, 确保送达
            use_enqueue = false;
            break;
        case FRAME_TYPE_STATUS:
            qos = 1;          // 状态帧: QoS1
            use_enqueue = false;
            break;
        default:
            continue;
        }

        int ret;
        if (use_enqueue) {
            ret = esp_mqtt_client_enqueue(
                s_mqtt_client,
                msg.topic,
                (const char *)&msg.payload,
                msg.payload_len,
                qos,
                0,      // retain = 0
                store);
        } else {
            ret = esp_mqtt_client_publish(
                s_mqtt_client,
                msg.topic,
                (const char *)&msg.payload,
                msg.payload_len,
                qos,
                0);     // retain = 0
        }

        if (ret < 0) {
            ESP_LOGW(TAG, "MQTT publish failed: topic=%s len=%d",
                     msg.topic, msg.payload_len);
        }
    }
}

/* =========================================================================
 * WiFi 事件处理 + 初始化 (保持原有逻辑)
 * ========================================================================= */

static void app_network_event_handler(void *arg,
                                      esp_event_base_t event_base,
                                      int32_t event_id,
                                      void *event_data)
{
    (void)arg;

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "WiFi STA started, connecting to SSID \"%s\"", APP_WIFI_STA_SSID);
        esp_wifi_connect();
        return;
    }

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *disconn = event_data;

        xEventGroupClearBits(s_wifi_event_group, APP_NETWORK_CONNECTED_BIT);

        ESP_LOGW(TAG,
                 "WiFi disconnected, reason=%d retry=%d/%d",
                 disconn->reason,
                 s_wifi_retry_count,
                 APP_WIFI_STA_MAX_RETRY);

        if (s_wifi_retry_count < APP_WIFI_STA_MAX_RETRY) {
            s_wifi_retry_count++;
            esp_wifi_connect();
            ESP_LOGI(TAG, "Retrying WiFi connection to \"%s\"", APP_WIFI_STA_SSID);
        } else {
            ESP_LOGE(TAG, "WiFi connect retries exhausted");
            xEventGroupSetBits(s_wifi_event_group, APP_NETWORK_FAIL_BIT);
        }

        return;
    }

    if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = event_data;

        s_wifi_retry_count = 0;
        xEventGroupClearBits(s_wifi_event_group, APP_NETWORK_FAIL_BIT);
        xEventGroupSetBits(s_wifi_event_group, APP_NETWORK_CONNECTED_BIT);

        ESP_LOGI(TAG,
                 "WiFi connected, got IPv4 " IPSTR,
                 IP2STR(&event->ip_info.ip));

        /* esp_wifi_remote 的 DHCP 可能不下发 DNS, 手动设置 */
        esp_netif_dns_info_t dns_info = {0};
        dns_info.ip.u_addr.ip4.addr = ipaddr_addr("8.8.8.8");
        dns_info.ip.type = ESP_IPADDR_TYPE_V4;
        esp_netif_set_dns_info(s_wifi_sta_netif, ESP_NETIF_DNS_MAIN, &dns_info);
        dns_info.ip.u_addr.ip4.addr = ipaddr_addr("114.114.114.114");
        esp_netif_set_dns_info(s_wifi_sta_netif, ESP_NETIF_DNS_BACKUP, &dns_info);
        ESP_LOGI(TAG, "DNS set: 8.8.8.8 / 114.114.114.114");
    }
}

static esp_err_t app_network_init_nvs(void)
{
    esp_err_t err = nvs_flash_init();

    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS needs erase, reinitializing");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }

    return err;
}

static esp_err_t app_network_prepare_stack(void)
{
    esp_err_t err;

    if (s_wifi_stack_initialized) {
        return ESP_OK;
    }

    err = app_network_init_nvs();
    if (err != ESP_OK) {
        return err;
    }

    err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    if (s_wifi_event_group == NULL) {
        s_wifi_event_group = xEventGroupCreate();
        if (s_wifi_event_group == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    if (s_wifi_sta_netif == NULL) {
        s_wifi_sta_netif = esp_netif_create_default_wifi_sta();
        if (s_wifi_sta_netif == NULL) {
            return ESP_FAIL;
        }
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK && err != ESP_ERR_WIFI_INIT_STATE) {
        return err;
    }

    err = esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID,
        &app_network_event_handler, NULL, &s_wifi_any_id_handler);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    err = esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP,
        &app_network_event_handler, NULL, &s_ip_got_ip_handler);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    s_wifi_stack_initialized = true;
    return ESP_OK;
}

esp_err_t app_network_bringup_sta(void)
{
    EventBits_t bits;
    esp_err_t err;

    err = app_network_prepare_stack();
    if (err != ESP_OK) {
        return err;
    }

    xEventGroupClearBits(
        s_wifi_event_group, APP_NETWORK_CONNECTED_BIT | APP_NETWORK_FAIL_BIT);

    if (!s_wifi_started) {
        wifi_config_t wifi_config = {
            .sta = {
                .ssid = APP_WIFI_STA_SSID,
                .password = APP_WIFI_STA_PASSWORD,
                .threshold.authmode = WIFI_AUTH_WPA2_PSK,
                .pmf_cfg = {
                    .capable = true,
                    .required = false,
                },
            },
        };

        ESP_LOGI(TAG, "Initializing WiFi STA with compile-time credentials");

        ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "set_mode");
        ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "set_storage");
        ESP_RETURN_ON_ERROR(
            esp_wifi_set_config(WIFI_IF_STA, &wifi_config), TAG, "set_config");
        ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");

        s_wifi_started = true;
    } else {
        wifi_ap_record_t ap_info;

        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
            ESP_LOGI(TAG, "WiFi STA already connected to \"%s\"", APP_WIFI_STA_SSID);
            xEventGroupSetBits(s_wifi_event_group, APP_NETWORK_CONNECTED_BIT);
            return ESP_OK;
        }

        ESP_LOGI(TAG, "WiFi STA already started, waiting for connection state");
        esp_wifi_connect();
    }

    bits = xEventGroupWaitBits(
        s_wifi_event_group,
        APP_NETWORK_CONNECTED_BIT | APP_NETWORK_FAIL_BIT,
        pdFALSE, pdFALSE,
        pdMS_TO_TICKS(APP_WIFI_STA_CONNECT_TIMEOUT_MS));

    if ((bits & APP_NETWORK_CONNECTED_BIT) != 0U) {
        return ESP_OK;
    }

    if ((bits & APP_NETWORK_FAIL_BIT) != 0U) {
        ESP_LOGE(TAG, "WiFi STA bring-up failed after %d retries", APP_WIFI_STA_MAX_RETRY);
        return ESP_FAIL;
    }

    ESP_LOGE(TAG, "WiFi STA bring-up timed out after %d ms", APP_WIFI_STA_CONNECT_TIMEOUT_MS);
    return ESP_ERR_TIMEOUT;
}

void app_network_tasks_create(void)
{
    BaseType_t ret;

    if (s_network_tasks_created) {
        ESP_LOGW(TAG, "network tasks already created, skip");
        return;
    }

    ret = xTaskCreatePinnedToCore(
        Task_UDP_Recv, "UDP_Recv",
        APP_TASK_UDP_RECV_STACK_SIZE, NULL,
        APP_TASK_UDP_RECV_PRIORITY, NULL,
        APP_TASK_UDP_RECV_CORE_ID);
    assert(ret == pdPASS);

    ret = xTaskCreatePinnedToCore(
        Task_MQTT_Pub, "MQTT_Pub",
        APP_TASK_MQTT_PUB_STACK_SIZE, NULL,
        APP_TASK_MQTT_PUB_PRIORITY, NULL,
        APP_TASK_MQTT_PUB_CORE_ID);
    assert(ret == pdPASS);

    s_network_tasks_created = true;
    ESP_LOGI(TAG, "network tasks created (UDP_Recv + MQTT_Pub)");
}
