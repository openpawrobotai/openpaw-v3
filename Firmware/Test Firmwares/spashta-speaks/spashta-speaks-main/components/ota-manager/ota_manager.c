/**
 * @file        ota_manager.c
 * @ingroup     components
 * @brief       Manage over the air update (OTA).
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 * @{
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "esp_system.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include <sys/socket.h>
#include <string.h>
#include "errno.h"
#include "ota_manager.h"
#include "logger.h"
#include "model.h"
#include "esp_crt_bundle.h"
#include "display_manager.h"

#define HASH_LEN 32 /* SHA-256 digest length */

static const char *TAG = "ota-man";
static TaskHandle_t task_ota_manager = NULL;
static TimerHandle_t otaRestartTimer;

esp_err_t _http_event_handler(esp_http_client_event_t *evt)
{
    switch (evt->event_id)
    {
    case HTTP_EVENT_ERROR:
        ESP_LOGD(TAG, "HTTP_EVENT_ERROR");
        break;
    case HTTP_EVENT_ON_CONNECTED:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_CONNECTED");
        break;
    case HTTP_EVENT_HEADER_SENT:
        ESP_LOGD(TAG, "HTTP_EVENT_HEADER_SENT");
        break;
    case HTTP_EVENT_ON_HEADER:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_HEADER, key=%s, value=%s", evt->header_key, evt->header_value);
        break;
    case HTTP_EVENT_ON_DATA:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_DATA, len=%d", evt->data_len);
        break;
    case HTTP_EVENT_ON_FINISH:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_FINISH");
        break;
    case HTTP_EVENT_DISCONNECTED:
        ESP_LOGD(TAG, "HTTP_EVENT_DISCONNECTED");
        break;
    case HTTP_EVENT_REDIRECT:
        ESP_LOGD(TAG, "HTTP_EVENT_REDIRECT");
        break;
    }
    return ESP_OK;
}

static void print_sha256(const uint8_t *image_hash, const char *label)
{
    char hash_print[HASH_LEN * 2 + 1];
    hash_print[HASH_LEN * 2] = 0;
    for (int i = 0; i < HASH_LEN; ++i)
    {
        sprintf(&hash_print[i * 2], "%02x", image_hash[i]);
    }
    ESP_LOGI(TAG, "%s %s", label, hash_print);
}

static void restartTimerCallback(TimerHandle_t xTimer)
{
    if (E_SCENE_ID_IDLE == systemSm_getScene())
    {
        esp_restart();
    }
}

static void ota_start(void)
{
    ESP_LOGI(TAG, "Starting OTA over HTTPS");
    char *url = (char *)calloc(PRJ_CONFIG_OTA_URL_MAX_LEN, sizeof(char));
    if (NULL != url)
    {
        if (otaSm_getUrl(url))
        {
            esp_http_client_config_t config = {
                .url = url,
                .crt_bundle_attach = esp_crt_bundle_attach,
                .event_handler = _http_event_handler,
                .keep_alive_enable = false,
            };
            esp_https_ota_config_t ota_config = {
                .http_config = &config,
            };
            logger_putStringLog("Starting OTA now..");
            vTaskDelay(pdMS_TO_TICKS(5000));
            
            systemSm_setScene(E_SCENE_ID_OTA_RUNNING);
            ESP_LOGI(TAG, "Attempting to download update from %s", config.url);

            int retry_count = 0;
            esp_err_t ret;
            do
            {
                ret = esp_https_ota(&ota_config);

                if (ret == ESP_OK)
                {
                    ESP_LOGI(TAG, "OTA Success");
                    logger_putStringLog("OTA Success, Rebooting when system is IDLE");
                    systemSm_setScene(E_SCENE_ID_IDLE);
                    displayManager_displayFrame(E_DISP_FRAME_OTA_COMPLETE);
                    otaRestartTimer = xTimerCreate("OTA restart",
                                                   pdMS_TO_TICKS(5000),
                                                   pdTRUE,
                                                   (void *)0,
                                                   restartTimerCallback);
                    xTimerStart(otaRestartTimer, pdTICKS_TO_MS(7000));
                    break;
                }
                else
                {
                    ESP_LOGE(TAG, "Firmware upgrade failed, retrying... (%d/%d)", retry_count + 1, PRJ_CONFIG_OTA_MAX_RETRIES);
                    logger_putStringLog("OTA failed, retrying...");
                    retry_count++;
                    vTaskDelay(pdMS_TO_TICKS(3000)); // Delay before retry
                }
            } while (retry_count < PRJ_CONFIG_OTA_MAX_RETRIES);

            if (ret != ESP_OK)
            {
                ESP_LOGE(TAG, "OTA failed after %d attempts, reverting to previous", PRJ_CONFIG_OTA_MAX_RETRIES);
                logger_putStringLog("OTA failed permanently, reverting to previous.");
            }
            otaSm_setRunning(false);
            otaSm_setAvailable(false);
            free(url);
        }
    }
}

static void ota_task(void *pvParameters)
{
    while (true)
    {
        if (E_WIFI_STATE_CONNECTED == wifiSm_getState())
        {
            if (!otaSm_isRunning())
            {
                ESP_LOGD(TAG, "OTA not running");
                if (otaSm_isAvailable())
                {
                    ESP_LOGD(TAG, "OTA available");
                    char *url = (char *)calloc(PRJ_CONFIG_OTA_URL_MAX_LEN, sizeof(char));
                    if (NULL != url)
                    {
                        ESP_LOGD(TAG, "Getting the URL");
                        if (otaSm_getUrl(url))
                        {
                            if (systemSm_getScene() == E_SCENE_ID_IDLE)
                            {
                                logger_putStringLog("Starting OTA update...");
                                otaSm_setRunning(true);
                                ota_start();
                            }
                            free(url);
                        }
                    }
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}

//! @brief Initialise and start the OTA manager
void otaManager_init(void)
{
    ESP_LOGI(TAG, "Starting OTA task");

    const esp_partition_t *configured = esp_ota_get_boot_partition();
    const esp_partition_t *running = esp_ota_get_running_partition();

    if (configured != running)
    {
        ESP_LOGW(TAG, "Configured OTA boot partition at offset 0x%08" PRIx32 ", but running from offset 0x%08" PRIx32,
                 configured->address, running->address);
        ESP_LOGW(TAG, "(This can happen if either the OTA boot data or preferred boot image become corrupted somehow.)");
    }
    ESP_LOGI(TAG, "Running partition type %d subtype %d (offset 0x%08" PRIx32 ")",
             running->type, running->subtype, running->address);

    uint8_t sha_256[HASH_LEN] = {0};
    esp_partition_t partition;

    // get sha256 digest for bootloader
    partition.address = ESP_BOOTLOADER_OFFSET;
    partition.size = ESP_PARTITION_TABLE_OFFSET;
    partition.type = ESP_PARTITION_TYPE_APP;
    esp_partition_get_sha256(&partition, sha_256);
    print_sha256(sha_256, "SHA-256 for bootloader: ");

    // get sha256 digest for running partition
    esp_partition_get_sha256(esp_ota_get_running_partition(), sha_256);
    print_sha256(sha_256, "SHA-256 for current firmware: ");

    xTaskCreatePinnedToCore(ota_task, "ota_man", 8192, NULL, 5, &task_ota_manager, 1);
}