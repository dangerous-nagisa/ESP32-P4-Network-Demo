#include "app_tasks_network.h"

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
#include "lwip/dns.h"

/* =========================================================================
 * WiFi 配置
 * ========================================================================= */

#define APP_WIFI_STA_SSID "YOUR_SSID"
#define APP_WIFI_STA_PASSWORD "YOUR_PASSWORD"
#define APP_WIFI_STA_MAX_RETRY 5
#define APP_WIFI_STA_CONNECT_TIMEOUT_MS 30000

/* =========================================================================
 * WiFi 内部状态
 * ========================================================================= */

#define APP_NETWORK_CONNECTED_BIT BIT0
#define APP_NETWORK_FAIL_BIT BIT1

static const char *TAG = "app_network";

static EventGroupHandle_t s_wifi_event_group = NULL;
static esp_netif_t *s_wifi_sta_netif = NULL;
static esp_event_handler_instance_t s_wifi_any_id_handler;
static esp_event_handler_instance_t s_ip_got_ip_handler;
static bool s_wifi_stack_initialized = false;
static bool s_wifi_started = false;
static int s_wifi_retry_count = 0;

/* =========================================================================
 * WiFi 事件处理
 * ========================================================================= */

static void app_network_event_handler(void *arg,
                                      esp_event_base_t event_base,
                                      int32_t event_id,
                                      void *event_data)
{
    (void)arg;

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START)
    {
        ESP_LOGI(TAG, "WiFi STA started, connecting to SSID \"%s\"", APP_WIFI_STA_SSID);
        esp_wifi_connect();
        return;
    }

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED)
    {
        const wifi_event_sta_disconnected_t *disconn = event_data;

        xEventGroupClearBits(s_wifi_event_group, APP_NETWORK_CONNECTED_BIT);

        ESP_LOGW(TAG,
                 "WiFi disconnected, reason=%d retry=%d/%d",
                 disconn->reason,
                 s_wifi_retry_count,
                 APP_WIFI_STA_MAX_RETRY);

        if (s_wifi_retry_count < APP_WIFI_STA_MAX_RETRY)
        {
            s_wifi_retry_count++;
            esp_wifi_connect();
            ESP_LOGI(TAG, "Retrying WiFi connection to \"%s\"", APP_WIFI_STA_SSID);
        }
        else
        {
            ESP_LOGE(TAG, "WiFi connect retries exhausted");
            xEventGroupSetBits(s_wifi_event_group, APP_NETWORK_FAIL_BIT);
        }

        return;
    }

    if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP)
    {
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

/* =========================================================================
 * NVS 初始化
 * ========================================================================= */

static esp_err_t app_network_init_nvs(void)
{
    esp_err_t err = nvs_flash_init();

    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_LOGW(TAG, "NVS needs erase, reinitializing");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }

    return err;
}

/* =========================================================================
 * 协议栈初始化
 * ========================================================================= */

static esp_err_t app_network_prepare_stack(void)
{
    esp_err_t err;

    if (s_wifi_stack_initialized)
    {
        return ESP_OK;
    }

    err = app_network_init_nvs();
    if (err != ESP_OK)
    {
        return err;
    }

    err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
    {
        return err;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
    {
        return err;
    }

    if (s_wifi_event_group == NULL)
    {
        s_wifi_event_group = xEventGroupCreate();
        if (s_wifi_event_group == NULL)
        {
            return ESP_ERR_NO_MEM;
        }
    }

    if (s_wifi_sta_netif == NULL)
    {
        s_wifi_sta_netif = esp_netif_create_default_wifi_sta();
        if (s_wifi_sta_netif == NULL)
        {
            return ESP_FAIL;
        }
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK && err != ESP_ERR_WIFI_INIT_STATE)
    {
        return err;
    }

    err = esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID,
        &app_network_event_handler, NULL, &s_wifi_any_id_handler);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
    {
        return err;
    }

    err = esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP,
        &app_network_event_handler, NULL, &s_ip_got_ip_handler);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
    {
        return err;
    }

    s_wifi_stack_initialized = true;
    return ESP_OK;
}

/* =========================================================================
 * WiFi STA 连接
 * ========================================================================= */

esp_err_t app_network_bringup_sta(void)
{
    EventBits_t bits;
    esp_err_t err;

    err = app_network_prepare_stack();
    if (err != ESP_OK)
    {
        return err;
    }

    xEventGroupClearBits(
        s_wifi_event_group, APP_NETWORK_CONNECTED_BIT | APP_NETWORK_FAIL_BIT);

    if (!s_wifi_started)
    {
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
    }
    else
    {
        wifi_ap_record_t ap_info;

        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK)
        {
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

    if ((bits & APP_NETWORK_CONNECTED_BIT) != 0U)
    {
        return ESP_OK;
    }

    if ((bits & APP_NETWORK_FAIL_BIT) != 0U)
    {
        ESP_LOGE(TAG, "WiFi STA bring-up failed after %d retries", APP_WIFI_STA_MAX_RETRY);
        return ESP_FAIL;
    }

    ESP_LOGE(TAG, "WiFi STA bring-up timed out after %d ms", APP_WIFI_STA_CONNECT_TIMEOUT_MS);
    return ESP_ERR_TIMEOUT;
}
