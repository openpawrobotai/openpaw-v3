/**
 ********************************************************************************
 * @file        audio_downloader.cpp
 * @ingroup     components
 * @brief       Download audio into SD card
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 ********************************************************************************
 */
#include "audio_manager.h"
#include "SD_MMC.h"
#include "audio_downloader.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "sd_card.h"
#include "model.h"
#include "esp_http_client.h"
#include "logger.h"
#include "esp_crt_bundle.h"
#include <esp_log.h>
#include "cJSON.h"
#include "display_manager.h"
#include <time.h>

#define MAX_HTTP_OUTPUT_BUFFER 1024
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define DWNL_QUEUE_SIZE 30

static const char *TAG = "dwnl";
static QueueHandle_t _downloadQ = NULL;
static tDwnlObject dwnlobj;
static TimerHandle_t _downloadReadyTimer = NULL;

/**
 * @brief Load and store downloaded data to SD card
 * @param data Pointer to data buffer
 * @param size Size of data to store
 */
static void ad_loadAndStore(const char *data, size_t size)
{
    if (systemSm_getScene() == E_SCENE_ID_DOWNLOADING_AUDIO && dwnlobj.valid == true)
    {
        char filename[50] = {0};
        File file;
        
        // Generate appropriate filename based on download type
        if (dwnlobj.rfid != PRJ_CONFIG_INTR_SYS_TAG_ID)
        {
            snprintf(filename, 50, "/dwnl/%" PRIu64 "/%02d.mp3", dwnlobj.rfid, dwnlobj.chapter);
            file = SD_MMC.open(filename, FILE_APPEND, true);
            
            // Create metadata file with size information
            char metaFilename[50] = {0};
            snprintf(metaFilename, 50, "/dwnl/%" PRIu64 "/%02d.meta", dwnlobj.rfid, dwnlobj.chapter);
            
            cJSON *metaRoot = cJSON_CreateObject();
            cJSON_AddNumberToObject(metaRoot, "size", size);
            cJSON_AddNumberToObject(metaRoot, "timestamp", (int64_t)time(NULL));
            
            char *metaString = cJSON_Print(metaRoot);
            File metaFile = SD_MMC.open(metaFilename, FILE_WRITE, true);
            if (metaFile) {
                metaFile.print(metaString);
                metaFile.close();
            }
            cJSON_Delete(metaRoot);
            free(metaString);
        }
        else
        {
            snprintf(filename, 50, "/intr/sys/%02d.mp3", dwnlobj.chapter);
            file = SD_MMC.open(filename, FILE_APPEND, true);
        }

        if (!file)
        {
            ESP_LOGE(TAG, "Failed to open file %s", filename);
            dwnlobj.valid = false;
        }
        else
        {
            uint32_t t0 = millis();
            dwnlobj.valid = file.write((uint8_t *)data, size);
            ESP_LOGD(TAG, "Written %d bytes in %" PRIu32 " ms", size, millis() - t0);
            file.close();
        }
    }
}

/**
 * @brief HTTP event handler for downloads
 * @param evt HTTP client event
 * @return esp_err_t ESP_OK on success
 */
static esp_err_t _http_event_handler(esp_http_client_event_t *evt)
{
    switch (evt->event_id)
    {
    case HTTP_EVENT_ERROR:
        ESP_LOGD(TAG, "HTTP_EVENT_ERROR");
        dwnlobj.valid = false;
        break;
    case HTTP_EVENT_ON_CONNECTED:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_CONNECTED");
        break;
    case HTTP_EVENT_HEADERS_SENT:
        ESP_LOGD(TAG, "HTTP_EVENT_HEADER_SENT");
        break;
    case HTTP_EVENT_ON_HEADER:
        if (strcmp(evt->header_key, "Content-Type") == 0 && 
            strcmp(evt->header_value, "audio/mpeg") == 0)
        {
            dwnlobj.valid = true;
        }
        break;
    case HTTP_EVENT_ON_DATA:
        if (dwnlobj.valid == true && systemSm_getScene() == E_SCENE_ID_DOWNLOADING_AUDIO)
        {
            ad_loadAndStore((const char *)evt->data, evt->data_len);
            vTaskDelay(pdMS_TO_TICKS(100)); // Yield CPU
        }
        else
        {
            esp_http_client_cancel_request(evt->client);
        }
        break;
    case HTTP_EVENT_ON_FINISH:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_FINISH");
        break;
    case HTTP_EVENT_DISCONNECTED:
        ESP_LOGD(TAG, "HTTP_EVENT_DISCONNECTED");
        break;
    default:
        break;
    }
    return ESP_OK;
}

/**
 * @brief Download a single file
 * @return true if download successful, false otherwise
 */
static bool ad_downloadFile(void)
{
    // Create directory if it doesn't exist
    if (dwnlobj.rfid != PRJ_CONFIG_INTR_SYS_TAG_ID)
    {
        char path[50] = {0};
        snprintf(path, 50, "/dwnl/%" PRIu64 "/", dwnlobj.rfid);
        if (!SD_MMC.exists(path))
        {
            SD_MMC.mkdir(path);
        }
        
        // Remove existing file if it exists
        char filename[50] = {0};
        snprintf(filename, 50, "/dwnl/%" PRIu64 "/%02d.mp3", dwnlobj.rfid, dwnlobj.chapter);
        if (SD_MMC.exists(filename))
        {
            SD_MMC.remove(filename);
        }
        
        // Remove existing metadata file if it exists
        char metaFilename[50] = {0};
        snprintf(metaFilename, 50, "/dwnl/%" PRIu64 "/%02d.meta", dwnlobj.rfid, dwnlobj.chapter);
        if (SD_MMC.exists(metaFilename))
        {
            SD_MMC.remove(metaFilename);
        }
    }

    // Configure HTTP client
    esp_http_client_config_t config = {
        .url = dwnlobj.url,
        .method = HTTP_METHOD_GET,
        .event_handler = _http_event_handler,
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
        .buffer_size = 65536,
        .buffer_size_tx = 4096,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    // Perform download
    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_err_t err = esp_http_client_perform(client);

    if (err == ESP_OK)
    {
        ESP_LOGD(TAG, "HTTP GET Status = %d, content_length = %" PRId64,
                 esp_http_client_get_status_code(client),
                 esp_http_client_get_content_length(client));
    }
    else
    {
        ESP_LOGE(TAG, "HTTP GET request failed: %s", esp_err_to_name(err));
        audioDownloader_downloadThis(dwnlobj); // Retry
        audioSm_setReadyToDownload(false);
    }
    esp_http_client_cleanup(client);

    return dwnlobj.valid;
}

/**
 * @brief Update context file with download status
 */
static void ad_updateContext(void)
{
    char ctxPath[100] = {0};
    snprintf(ctxPath, sizeof(ctxPath), "/dwnl/%" PRIu64 "/ctx.json", dwnlobj.rfid);

    cJSON *root = NULL;
    
    // Try to read existing context file
    if (SD_MMC.exists(ctxPath))
    {
        File ctxFile = SD_MMC.open(ctxPath, FILE_READ);
        if (ctxFile)
        {
            size_t len = ctxFile.size();
            if (len > 0)
            {
                char *buffer = (char *)malloc(len + 1);
                if (buffer)
                {
                    ctxFile.readBytes(buffer, len);
                    buffer[len] = '\0';
                    root = cJSON_Parse(buffer);
                    free(buffer);
                }
            }
            ctxFile.close();
        }
    }

    // Create new context if needed
    if (!root)
    {
        root = cJSON_CreateObject();
        cJSON_AddNumberToObject(root, "maxChapters", 0);
        cJSON_AddNumberToObject(root, "downloadedChapters", 0);
        cJSON_AddNumberToObject(root, "lastChapter", 1);
        cJSON_AddNumberToObject(root, "seek", 0);
    }

    // Count actual downloaded MP3 files
    char folderPath[50];
    snprintf(folderPath, sizeof(folderPath), "/dwnl/%" PRIu64, dwnlobj.rfid);
    uint8_t mp3Count = 0;

    File folder = SD_MMC.open(folderPath);
    if (folder && folder.isDirectory())
    {
        File file = folder.openNextFile();
        while (file)
        {
            String fileName = file.name();
            if (!file.isDirectory() && fileName.endsWith(".mp3"))
            {
                mp3Count++;
            }
            file = folder.openNextFile();
        }
        folder.close();
    }

    // Update context
    cJSON *dlCh = cJSON_GetObjectItem(root, "downloadedChapters");
    if (!dlCh)
    {
        cJSON_AddNumberToObject(root, "downloadedChapters", mp3Count);
    }
    else
    {
        dlCh->valueint = mp3Count;
    }

    // Save updated context
    char *updatedJson = cJSON_PrintUnformatted(root);
    if (updatedJson)
    {
        File ctxFileWrite = SD_MMC.open(ctxPath, FILE_WRITE);
        if (ctxFileWrite)
        {
            ctxFileWrite.print(updatedJson);
            ctxFileWrite.close();
        }
        free(updatedJson);
    }
    cJSON_Delete(root);
}

/**
 * @brief Download a single chapter
 */
static void ad_dwnlChapter(void)
{
    char filename[50] = {0};
    snprintf(filename, 50, "/dwnl/%" PRIu64 "/%02d.mp3", dwnlobj.rfid, dwnlobj.chapter);
    
    if (!SD_MMC.exists(filename))
    {
        ESP_LOGI(TAG, "Starting download into %s", filename);
        dwnlobj.valid = true;
        systemSm_setScene(E_SCENE_ID_DOWNLOADING_AUDIO);

        if (ad_downloadFile())
        {
            char msg[100] = {0};
            snprintf(msg, 100, "File %s downloaded successfully", filename);
            logger_putStringLog(msg);
            logger_putRfidDownloadState(dwnlobj.rfid, dwnlobj.chapter);
            ad_updateContext();
        }
        else
        {
            char msg[100] = {0};
            snprintf(msg, 100, "Download failed for %s, will retry", filename);
            logger_putStringLog(msg);
            audioDownloader_downloadThis(dwnlobj);
            SD_MMC.remove(filename);
        }
    }
}

/**
 * @brief Download all chapters for an RFID folder
 */
static void ad_dwnlFolder(void)
{
    char path[100] = {0};
    snprintf(path, sizeof(path), "/dwnl/%" PRIu64 "/ctx.json", dwnlobj.rfid);

    // Get total chapters from server
    char card_rfid[20] = {0};
    snprintf(card_rfid, sizeof(card_rfid), "%" PRIu64, dwnlobj.rfid);
    uint8_t totalChapters = 0;

    esp_http_client_config_t config = {
        .url = PRJ_CONFIG_AUDIO_CHAPTERS_API,
        .method = HTTP_METHOD_GET,
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client)
    {
        esp_err_t err = esp_http_client_perform(client);
        if (err == ESP_OK)
        {
            int content_length = esp_http_client_get_content_length(client);
            if (content_length > 0)
            {
                char *buffer = (char *)malloc(content_length + 1);
                if (buffer)
                {
                    esp_http_client_read_response(client, buffer, content_length);
                    buffer[content_length] = '\0';

                    cJSON *root = cJSON_Parse(buffer);
                    if (root)
                    {
                        cJSON *data = cJSON_GetObjectItem(root, "data");
                        if (data)
                        {
                            cJSON *chaptersCount = cJSON_GetObjectItem(data, "chaptersCount");
                            if (cJSON_IsNumber(chaptersCount))
                            {
                                totalChapters = chaptersCount->valueint;
                            }
                        }
                        cJSON_Delete(root);
                    }
                    free(buffer);
                }
            }
        }
        esp_http_client_cleanup(client);
    }

    // Queue downloads for all chapters
    for (uint8_t i = 1; i <= totalChapters; i++)
    {
        tDwnlObject obj;
        obj.type = E_DWNL_CHAPTER;
        obj.rfid = dwnlobj.rfid;
        obj.chapter = i;
        snprintf(obj.url, sizeof(obj.url), "%s/%" PRIu64 "/%02d.mp3", 
                PRJ_CONFIG_AUDIO_CMS_STATIC_LINK_HEADER, dwnlobj.rfid, i);
        obj.valid = false;
        audioDownloader_downloadThis(obj);
    }
}

/**
 * @brief Download internal system files
 */
static void ad_dwnlIntrFolder(void)
{
    char card_rfid[20] = {0};
    snprintf(card_rfid, sizeof(card_rfid), "%" PRIu64, dwnlobj.rfid);
    
    // Get total chapters for internal files
    uint8_t chapters = 0;
    esp_http_client_config_t config = {
        .url = PRJ_CONFIG_AUDIO_CHAPTERS_API,
        .method = HTTP_METHOD_GET,
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client)
    {
        esp_err_t err = esp_http_client_perform(client);
        if (err == ESP_OK)
        {
            int content_length = esp_http_client_get_content_length(client);
            if (content_length > 0)
            {
                char *buffer = (char *)malloc(content_length + 1);
                if (buffer)
                {
                    esp_http_client_read_response(client, buffer, content_length);
                    buffer[content_length] = '\0';

                    cJSON *root = cJSON_Parse(buffer);
                    if (root)
                    {
                        cJSON *data = cJSON_GetObjectItem(root, "data");
                        if (data)
                        {
                            cJSON *chaptersCount = cJSON_GetObjectItem(data, "chaptersCount");
                            if (cJSON_IsNumber(chaptersCount))
                            {
                                chapters = chaptersCount->valueint;
                            }
                        }
                        cJSON_Delete(root);
                    }
                    free(buffer);
                }
            }
        }
        esp_http_client_cleanup(client);
    }

    // Queue downloads for all internal chapters
    for (uint8_t i = 1; i <= chapters; i++)
    {
        tDwnlObject obj;
        obj.type = E_DWNL_CHAPTER;
        obj.rfid = dwnlobj.rfid;
        obj.chapter = i;
        snprintf(obj.url, sizeof(obj.url), "%s/%" PRIu64 "/%02d.mp3", 
                PRJ_CONFIG_AUDIO_CMS_STATIC_LINK_HEADER, dwnlobj.rfid, i);
        obj.valid = false;
        audioDownloader_downloadThis(obj);
    }
}

/**
 * @brief Timer callback for download readiness
 */
static void ad_downloadReadyTimerCb(TimerHandle_t xTimer)
{
#if PRJ_CONFIG_DOWNLOAD_INTR_FILES == 1
    tDwnlObject obj;
    obj.type = E_DWNL_INTERNAL_FOLDER;
    obj.rfid = PRJ_CONFIG_INTR_SYS_TAG_ID;
    audioDownloader_downloadThis(obj);
#endif
    audioSm_setReadyToDownload(true);
}

/**
 * @brief Main downloader task
 */
static void dwnl_task(void *pvParameters)
{
    uint16_t taskDelay = PRJ_CONFIG_AUDIO_DOWNLOADER_DELAY;
    uint32_t readyDelay = PRJ_CONFIG_AUDIO_DOWNLOADER_WAIT_TIME;
    
    _downloadQ = xQueueCreate(DWNL_QUEUE_SIZE, sizeof(tDwnlObject));
    if (_downloadQ != NULL)
    {
        ESP_LOGI(TAG, "Downloader task started");
        while (true)
        {
            vTaskDelay(pdMS_TO_TICKS(taskDelay));
            
            if (wifiSm_getState() != E_WIFI_STATE_CONNECTED)
            {
                continue;
            }

            if (systemSm_getScene() == E_SCENE_ID_IDLE)
            {
                if (_downloadReadyTimer == NULL)
                {
                    _downloadReadyTimer = xTimerCreate("downloadreadytimer", 
                        pdMS_TO_TICKS(readyDelay), pdTRUE, (void *)0, ad_downloadReadyTimerCb);
                    xTimerStart(_downloadReadyTimer, 0);
                }
            }
            else if (_downloadReadyTimer != NULL)
            {
                xTimerStop(_downloadReadyTimer, 0);
                _downloadReadyTimer = NULL;
                audioSm_setReadyToDownload(false);
            }

            if (audioSm_isReadyToDownload() && systemSm_getScene() == E_SCENE_ID_IDLE)
            {
                memset(dwnlobj.url, 0x00, sizeof(dwnlobj.url));
                if (xQueueReceive(_downloadQ, &dwnlobj, 10) == pdPASS)
                {
                    if (dwnlobj.rfid == PRJ_CONFIG_RADIO_TAG_ID || 
                        dwnlobj.rfid == PRJ_CONFIG_SLEEP_SOUND_TAG)
                    {
                        continue;
                    }

                    switch (dwnlobj.type)
                    {
                        case E_DWNL_CHAPTER:
                            ad_dwnlChapter();
                            break;
                        case E_DWNL_FOLDER:
                            ad_dwnlFolder();
                            break;
                        case E_DWNL_INTERNAL_FOLDER:
                            ad_dwnlIntrFolder();
                            break;
                        default:
                            break;
                    }

                    if (systemSm_getScene() == E_SCENE_ID_DOWNLOADING_AUDIO)
                    {
                        systemSm_setScene(E_SCENE_ID_IDLE);
                    }
                }
                else
                {
                    audioSm_setReadyToDownload(false);
                    vTaskDelay(pdMS_TO_TICKS(3000));
                    displayManager_displayFrame(E_DISP_FRAME_NONE);
                }
            }
        }
    }
    else
    {
        ESP_LOGE(TAG, "Failed to create download queue");
    }
}

/**
 * @brief Initialize the audio downloader
 */
void audioDownloader_init(void)
{
#if PRJ_CONFIG_ENABLE_DOWNLOADER == 1
    xTaskCreatePinnedToCore(dwnl_task, "dwnl", 9216, NULL, 5, NULL, 0);
#endif
}

/**
 * @brief Queue a download request
 * @param obj Download object
 * @return true if queued successfully
 */
bool audioDownloader_downloadThis(tDwnlObject obj)
{
    bool ret = false;
    if (_downloadQ != NULL)
    {
        obj.valid = false;
        ret = (xQueueSend(_downloadQ, &obj, portMAX_DELAY) == pdTRUE);
        
        char msg[100] = {0};
        if (obj.type == E_DWNL_CHAPTER)
        {
            snprintf(msg, 100, "Download scheduled for %" PRIu64 "/%02d", obj.rfid, obj.chapter);
        }
        else
        {
            snprintf(msg, 100, "Download scheduled for All files in %" PRIu64, obj.rfid);
        }
        logger_putStringLog(msg);
        displayManager_displayFrame(E_DISP_FRAME_AUDIO_DOWNLOAD);
    }
    return ret;
}