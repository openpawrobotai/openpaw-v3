/**
 ********************************************************************************
 * @file        audio_downloader.h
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

#define MAX_HTTP_OUTPUT_BUFFER 1024

#define MIN(a, b) ((a) < (b) ? (a) : (b))

#define DWNL_QUEUE_SIZE 30

static const char *TAG = "dwnl";
static QueueHandle_t _downloadQ = NULL;
static tDwnlObject dwnlobj;
static TimerHandle_t _downloadReadyTimer = NULL;

static void ad_loadAndStore(const char *data, size_t size)
{
    if (systemSm_getScene() == E_SCENE_ID_DOWNLOADING_AUDIO && dwnlobj.valid == true)
    {
        char filename[50] = {0};
        File file;
        if (dwnlobj.rfid != PRJ_CONFIG_INTR_SYS_TAG_ID)
        {
            snprintf(filename, 50, "/dwnl/%" PRIu64 "/%02d.mp3", dwnlobj.rfid, dwnlobj.chapter);
            file = SD_MMC.open(filename, FILE_APPEND, true);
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
            ESP_LOGD(TAG, "File open, now writing");
            ESP_LOGD(TAG, "writing %d bytes", size);
            uint32_t t0 = millis();
            dwnlobj.valid = file.write((uint8_t *)data, size);
            ESP_LOGD(TAG, "done in %" PRIu32 " ms", millis() - t0);
            file.close();
        }
    }
}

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
        ESP_LOGD(TAG, "HTTP_EVENT_ON_HEADER, key=%s, value=%s", evt->header_key, evt->header_value);
        if (strcmp(evt->header_key, "Content-Type") == 0)
        {
            if (strcmp(evt->header_value, "audio/mpeg") == 0)
            {
                ESP_LOGD(TAG, "validated audio file");
                dwnlobj.valid = true;
            }
        }
        break;
    case HTTP_EVENT_ON_DATA:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_DATA, len=%d", evt->data_len);
        ESP_LOGD(TAG, "Scene = %d, validity = %d", systemSm_getScene(), dwnlobj.valid);
        if (dwnlobj.valid == true && systemSm_getScene() == E_SCENE_ID_DOWNLOADING_AUDIO)
        {
            ad_loadAndStore((const char *)evt->data, evt->data_len);
            // yeild CPU for other tasks
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        else
        {
            ESP_LOGW(TAG, "Stopping download as device no more idle");
            esp_http_client_cancel_request(evt->client);
        }
        break;
    case HTTP_EVENT_ON_FINISH:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_FINISH");
        break;
    case HTTP_EVENT_DISCONNECTED:
        ESP_LOGD(TAG, "HTTP_EVENT_DISCONNECTED");
        break;
    case HTTP_EVENT_REDIRECT:
        ESP_LOGD(TAG, "HTTP_EVENT_REDIRECT");
        esp_http_client_set_header(evt->client, "From", "user@example.com");
        esp_http_client_set_header(evt->client, "Accept", "text/html");
        esp_http_client_set_redirection(evt->client);
        break;
    }
    return ESP_OK;
}

static bool ad_downloadFile(void)
{
    // GET request to download into bytes
    if (dwnlobj.rfid != PRJ_CONFIG_INTR_SYS_TAG_ID)
    {
        char path[50] = {0};
        snprintf(path, 50, "/dwnl/%" PRIu64 "/", dwnlobj.rfid);
        if (!SD_MMC.exists(path))
        {
            SD_MMC.mkdir(path);
        }
    }
    else
    {
        if (!SD_MMC.exists("/intr/sys/"))
        {
            SD_MMC.mkdir("/intr/sys/");
        }
        char path[50] = {0};
        snprintf(path, 50, "/intr/sys/%02d.mp3", dwnlobj.chapter);
        if (SD_MMC.exists(path))
        {
            ESP_LOGI(TAG, "Removing file to replace %s", path);
            SD_MMC.remove(path);
        }
    }
    // start download
    esp_http_client_config_t config = {
        .url = dwnlobj.url,
        .method = HTTP_METHOD_GET,
        .event_handler = _http_event_handler,
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
        .buffer_size = 16384,
        .buffer_size_tx = 4096,
        .crt_bundle_attach = esp_crt_bundle_attach, // Attach the certificate bundle
    };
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
        audioDownloader_downloadThis(dwnlobj);
        audioSm_setReadyToDownload(false);
    }
    esp_http_client_cleanup(client);

    return dwnlobj.valid;
}

static void ad_updateContext(void)
{
    char ctxPath[100] = {0};
    snprintf(ctxPath, sizeof(ctxPath), "/dwnl/%" PRIu64 "/ctx.json", dwnlobj.rfid);

    if (!SD_MMC.exists(ctxPath))
    {
        ESP_LOGW(TAG, "ctx.json not found, cannot update context.");
        return;
    }

    File ctxFile = SD_MMC.open(ctxPath, FILE_READ);
    if (!ctxFile)
    {
        ESP_LOGE(TAG, "Failed to open ctx.json for reading.");
        return;
    }

    size_t len = ctxFile.size();
    if (len == 0)
    {
        ESP_LOGW(TAG, "ctx.json is empty.");
        ctxFile.close();
        return;
    }

    char *buffer = (char *)malloc(len + 1);
    if (!buffer)
    {
        ESP_LOGE(TAG, "Failed to allocate memory for ctx.json.");
        ctxFile.close();
        return;
    }

    ctxFile.readBytes(buffer, len);
    buffer[len] = '\0';
    ctxFile.close();

    cJSON *root = cJSON_Parse(buffer);
    free(buffer);

    if (!root)
    {
        ESP_LOGE(TAG, "Failed to parse ctx.json.");
        return;
    }

    // Try getting existing key
    cJSON *dlCh = cJSON_GetObjectItem(root, "downloadedChapters");

    // Now count actual .mp3 files
    char folderPath[50];
    snprintf(folderPath, sizeof(folderPath), "/dwnl/%" PRIu64, dwnlobj.rfid);

    File folder = SD_MMC.open(folderPath);
    if (!folder || !folder.isDirectory())
    {
        ESP_LOGE(TAG, "Failed to open download folder: %s", folderPath);
        cJSON_Delete(root);
        return;
    }

    uint8_t mp3Count = 0;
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

    // If key was missing, create it
    if (!dlCh)
    {
        ESP_LOGW(TAG, "downloadedChapters key missing, creating...");
        dlCh = cJSON_AddNumberToObject(root, "downloadedChapters", mp3Count);
    }
    else if (cJSON_IsNumber(dlCh))
    {
        // Otherwise update
        dlCh->valueint = mp3Count;
    }
    else
    {
        ESP_LOGW(TAG, "downloadedChapters exists but invalid. Replacing...");
        cJSON_ReplaceItemInObject(root, "downloadedChapters", cJSON_CreateNumber(mp3Count));
    }

    ESP_LOGI(TAG, "Updated downloadedChapters = %d", mp3Count);

    // Save updated JSON
    char *updatedJson = cJSON_PrintUnformatted(root);
    if (updatedJson)
    {
        File ctxFileWrite = SD_MMC.open(ctxPath, FILE_WRITE);
        if (ctxFileWrite)
        {
            ctxFileWrite.print(updatedJson);
            ctxFileWrite.close();
            ESP_LOGI(TAG, "Context file updated successfully.");
        }
        else
        {
            ESP_LOGE(TAG, "Failed to open ctx.json for writing.");
        }
        free(updatedJson);
    }
    cJSON_Delete(root);
}

static void ad_dwnlChapter(void)
{
    char filename[50] = {0};
    snprintf(filename, 50, "/dwnl/%" PRIu64 "/%02d.mp3", dwnlobj.rfid, dwnlobj.chapter);
    if (!SD_MMC.exists(filename))
    {
        // start downloading this one
        ESP_LOGI(TAG, "Starting to download into %s", filename);
        dwnlobj.valid = true;
        systemSm_setScene(E_SCENE_ID_DOWNLOADING_AUDIO);

        ad_downloadFile();
        if (dwnlobj.valid == false)
        {
            char msg[100] = {0};
            snprintf(msg, 100, "Download failed for %s, will try again later", filename);
            logger_putStringLog(msg);
            ESP_LOGE(TAG, "Download failed for %s, will try again later", filename);
            audioDownloader_downloadThis(dwnlobj);
            SD_MMC.remove(filename);
        }
        else
        {
            char msg[100] = {0};
            snprintf(msg, 100, "File %s downloaded and available locally for future", filename);
            logger_putStringLog(msg);
            logger_putRfidDownloadState(dwnlobj.rfid, dwnlobj.chapter);
            ad_updateContext();
            ESP_LOGI(TAG, "File %s downloaded and available locally for future", filename);
        }
    }
    // else skip it, already downloaded
}

static bool ad_parseResponse(char *data, size_t data_len)
{
    bool ret = false;
    // do parsing!
    if (NULL == data || 0 == data_len)
    {
        return ret;
    }
    cJSON *json = cJSON_ParseWithLength(data, data_len);

    cJSON *success = cJSON_GetObjectItemCaseSensitive(json, "success");
    if (!cJSON_IsBool(success))
    {
        ESP_LOGE(TAG, "Wrong value received for success");
#if PRJ_CONFIG_DEV_TEST == 1
        ESP_LOGI(TAG, "Failed Data length %d", data_len);
#endif
        ret = false;
    }
    else
    {
        if (success->valueint == 1)
        {
            cJSON *json_data = cJSON_GetObjectItemCaseSensitive(json, "data");
            if (json_data == NULL)
            {
                const char *error_ptr = cJSON_GetErrorPtr();
                ESP_LOGE(TAG, "Error parsing JSON: %s\n", error_ptr);
                ret = false;
                goto end;
            }

            // Get the "size" value
            cJSON *size_obj = cJSON_GetObjectItem(json_data, "size");
            if (!cJSON_IsNumber(size_obj))
            {
                ESP_LOGE(TAG, "Missing or invalid 'size' value\n");
                ret = false;
                goto end;
            }
            if ((uint8_t)size_obj->valuedouble == 0)
            {
                ESP_LOGE(TAG, "Received invalid value in size = %d", (uint8_t)size_obj->valuedouble);
                ret = false;
                goto end;
            }

            // Get the "chapters" array
            cJSON *chapters = cJSON_GetObjectItem(json_data, "chapters");
            if (chapters == NULL || !cJSON_IsArray(chapters))
            {
                ESP_LOGE(TAG, "Missing or invalid 'chapters' array\n");
                ret = false;
                goto end;
            }
            // Loop through each chapter in the array
            cJSON *chapter;
            uint8_t i = 0;

            cJSON_ArrayForEach(chapter, chapters)
            {
                cJSON *updated_at = cJSON_GetObjectItemCaseSensitive(chapter, "updated_at");
                if (cJSON_IsNumber(updated_at))
                {
                    dwnlobj.updated_at_ts = (long long)updated_at->valuedouble;
                    ESP_LOGI(TAG, "audio updated_at: %" PRIu64, dwnlobj.updated_at_ts);
                }
                else
                {
                    ESP_LOGE(TAG, "updated_at not found or not a number, continuing");
                }
                if (dwnlobj.last_update_ts >= dwnlobj.updated_at_ts && dwnlobj.rfid == PRJ_CONFIG_INTR_SYS_TAG_ID)
                {
                    ESP_LOGW(TAG, "Internal files download not needed, breaking");
                    break;
                }
                // Access the "audio" object within each chapter
                cJSON *audio = cJSON_GetObjectItem(chapter, "audio");
                if (audio == NULL)
                {
                    continue; // Skip to the next chapter if "audio" is missing
                }

                // Get the "url" value
                cJSON *url_obj = cJSON_GetObjectItem(audio, "url");
                if (!cJSON_IsString(url_obj))
                {
                    continue; // Skip to the next chapter if "url" is missing or invalid
                }
                ESP_LOGI(TAG, "Audio URL to download %s", url_obj->valuestring);
                tDwnlObject obj;
                memset(obj.url, 0x00, sizeof(obj.url));
                obj.type = E_DWNL_CHAPTER;
                obj.rfid = dwnlobj.rfid;
                obj.chapter = i + 1;
                obj.valid = false;
                memcpy(obj.url, url_obj->valuestring, strlen(url_obj->valuestring));
                audioDownloader_downloadThis(obj);
                i++;
            }
            ret = true;
            goto end;
        }
        else
        {
            ESP_LOGE(TAG, "Failure received from cms");
            logger_putStringLog("Download failed");
            ret = false;
        }
    }
end:
    cJSON_Delete(json);
    return ret;
}

static esp_err_t _folder_http_event_handler(esp_http_client_event_t *evt)
{
    static char *output_buffer; // Buffer to store response of http request from event handler
    static int output_len;      // Stores number of bytes read
    switch (evt->event_id)
    {
    case HTTP_EVENT_ERROR:
        ESP_LOGD(TAG, "HTTP_EVENT_ERROR");
        break;
    case HTTP_EVENT_ON_CONNECTED:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_CONNECTED");
        break;
    case HTTP_EVENT_HEADERS_SENT:
        ESP_LOGD(TAG, "HTTP_EVENT_HEADER_SENT");
        break;
    case HTTP_EVENT_ON_HEADER:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_HEADER, key=%s, value=%s", evt->header_key, evt->header_value);
        break;
    case HTTP_EVENT_ON_DATA:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_DATA, len=%d", evt->data_len);
        // Clean the buffer in case of a new request
        if (output_len == 0 && evt->user_data)
        {
            // we are just starting to copy the output data into the use
            memset(evt->user_data, 0, MAX_HTTP_OUTPUT_BUFFER);
        }
        /*
         *  Check for chunked encoding is added as the URL for chunked encoding used in this example returns binary data.
         *  However, event handler can also be used in case chunked encoding is used.
         */
        if (!esp_http_client_is_chunked_response(evt->client))
        {
            // If user_data buffer is configured, copy the response into the buffer
            int copy_len = 0;
            if (evt->user_data)
            {
                // The last byte in evt->user_data is kept for the NULL character in case of out-of-bound access.
                copy_len = MIN(evt->data_len, (MAX_HTTP_OUTPUT_BUFFER - output_len));
                if (copy_len)
                {
                    memcpy((char *)evt->user_data + output_len, evt->data, copy_len);
                }
            }
            else
            {
                int content_len = esp_http_client_get_content_length(evt->client);
                if (output_buffer == NULL)
                {
                    // We initialize output_buffer with 0 because it is used by strlen() and similar functions therefore should be null terminated.
                    output_buffer = (char *)calloc(content_len + 1, sizeof(char));
                    output_len = 0;
                    if (output_buffer == NULL)
                    {
                        ESP_LOGE(TAG, "Failed to allocate memory for output buffer");
                        return ESP_FAIL;
                    }
                }
                copy_len = MIN(evt->data_len, (content_len - output_len));
                if (copy_len)
                {
                    memcpy(output_buffer + output_len, evt->data, copy_len);
                }
            }
            output_len += copy_len;
        }

        break;
    case HTTP_EVENT_ON_FINISH:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_FINISH");
        ad_parseResponse(output_buffer, output_len);
        free(output_buffer);
        output_buffer = NULL;
        break;
    case HTTP_EVENT_DISCONNECTED:
        ESP_LOGD(TAG, "HTTP_EVENT_DISCONNECTED");
        break;
    case HTTP_EVENT_REDIRECT:
        ESP_LOGD(TAG, "HTTP_EVENT_REDIRECT");
        esp_http_client_set_header(evt->client, "From", "user@example.com");
        esp_http_client_set_header(evt->client, "Accept", "text/html");
        esp_http_client_set_redirection(evt->client);
        break;
    }
    return ESP_OK;
}

static bool ad_getCdnLinks(const char *rfid)
{
    ESP_LOGD(TAG, "Getting CDN link!!");
    char _url[256] = {0x00};
    strcat(_url, PRJ_CONFIG_CMS_URL);
    strcat(_url, "/api/v1/program/getchapter/");
    char album[] = "";
    snprintf(album, 20, "%s/", rfid);
    strcat(_url, album);
    strcat(_url, "?app_id=");
    strcat(_url, PRJ_CONFIG_CMS_APP_ID);
    strcat(_url, "&apikey=");
    strcat(_url, PRJ_CONFIG_CMS_API_KEY);

    bool ret = false;
    esp_http_client_config_t config = {
        .url = _url,
        .method = HTTP_METHOD_GET,
        .event_handler = _folder_http_event_handler,
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
        .buffer_size = 8192,
        .buffer_size_tx = 8192,
        .crt_bundle_attach = esp_crt_bundle_attach, // Attach the certificate bundle
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);

    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK)
    {
        ESP_LOGI(TAG, "HTTP GET Status = %d, content_length = %" PRId64,
                 esp_http_client_get_status_code(client),
                 esp_http_client_get_content_length(client));
        ret = true;
    }
    else
    {
        ESP_LOGE(TAG, "HTTP GET request failed: %s", esp_err_to_name(err));
        logger_putStringLog("Problem connecting to CMS");
        ret = false;
    }
    esp_http_client_cleanup(client);

    return ret;
}

static uint8_t ad_getTotalChapters(const char *rfid)
{
    char url[128] = {0};
    snprintf(url, sizeof(url), "%s/%s", PRJ_CONFIG_AUDIO_CHAPTERS_API, rfid);

    esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL)
    {
        ESP_LOGE(TAG, "Failed to initialize HTTP client");
        return 0;
    }

    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to open HTTP connection: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return 0;
    }

    int content_length = esp_http_client_fetch_headers(client);
    if (content_length <= 0)
    {
        ESP_LOGE(TAG, "Failed to fetch headers or empty content");
        esp_http_client_cleanup(client);
        return 0;
    }

    ESP_LOGI(TAG, "Content length: %d", content_length);

    char *buffer = (char *)malloc(content_length + 1);
    if (!buffer)
    {
        ESP_LOGE(TAG, "Memory allocation failed");
        esp_http_client_cleanup(client);
        return 0;
    }

    int read_len = esp_http_client_read_response(client, buffer, content_length);
    buffer[read_len] = '\0';

    ESP_LOGD(TAG, "Read %d bytes", read_len);
    ESP_LOGD(TAG, "raw JSON: %s", buffer);

    esp_http_client_cleanup(client);

    if (read_len <= 0)
    {
        ESP_LOGE(TAG, "Failed to read response body");
        free(buffer);
        return 0;
    }

    cJSON *root = cJSON_Parse(buffer);
    free(buffer);

    if (!root)
    {
        ESP_LOGE(TAG, "Failed to parse JSON");
        return 0;
    }

    cJSON *data = cJSON_GetObjectItem(root, "data");
    uint8_t chapters = 0;

    if (cJSON_IsObject(data))
    {
        cJSON *chaptersCount = cJSON_GetObjectItem(data, "chaptersCount");
        cJSON *updatedAt = cJSON_GetObjectItem(data, "updatedAt");

        if (cJSON_IsNumber(chaptersCount))
        {
            chapters = (uint8_t)chaptersCount->valueint;
            ESP_LOGI(TAG, "Total chapters for RFID %s: %d", rfid, chapters);
        }
        else
        {
            ESP_LOGE(TAG, "Missing or invalid 'chaptersCount' for RFID %s", rfid);
        }

        if (cJSON_IsNumber(updatedAt))
        {
            dwnlobj.updated_at_ts = (uint64_t)updatedAt->valuedouble;
            ESP_LOGI(TAG, "UpdatedAt (ms): %" PRId64, dwnlobj.updated_at_ts);
        }
        else
        {
            ESP_LOGW(TAG, "Missing or invalid 'updatedAt' in JSON");
        }
    }
    else
    {
        ESP_LOGE(TAG, "'data' is not an object in JSON");
    }

    cJSON_Delete(root);
    return chapters;
}

static void ad_dwnlFolder(void)
{
    char path[100] = {0};
    snprintf(path, sizeof(path), "/dwnl/%" PRIu64 "/ctx.json", dwnlobj.rfid);

    bool proceedDownload = true;
    uint8_t totalChapters = 0;
    uint8_t downloadedChapters = 0;

    if (SD_MMC.exists(path))
    {
        ESP_LOGI(TAG, "ctx.json found, checking status...");
        File ctxFile = SD_MMC.open(path, FILE_READ);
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
                    ctxFile.close();

                    cJSON *root = cJSON_Parse(buffer);
                    free(buffer);

                    if (root)
                    {
                        cJSON *maxCh = cJSON_GetObjectItem(root, "maxChapters");
                        cJSON *dlCh = cJSON_GetObjectItem(root, "downloadedChapters");

                        if (cJSON_IsNumber(maxCh) && cJSON_IsNumber(dlCh))
                        {
                            totalChapters = maxCh->valueint;
                            downloadedChapters = dlCh->valueint;
                            ESP_LOGI(TAG, "maxChapters: %d, downloadedChapters: %d", totalChapters, downloadedChapters);

                            if (totalChapters == downloadedChapters)
                            {
                                ESP_LOGI(TAG, "All chapters already downloaded. Skipping download.");
                                proceedDownload = false;
                            }
                        }
                        else
                        {
                            ESP_LOGW(TAG, "ctx.json missing important keys. Regenerating context...");
                            cJSON_Delete(root);

                            char card_rfid[20] = {0};
                            snprintf(card_rfid, sizeof(card_rfid), "%" PRIu64, dwnlobj.rfid);

                            totalChapters = ad_getTotalChapters(card_rfid);
                            downloadedChapters = 0;

                            cJSON *newRoot = cJSON_CreateObject();
                            if (newRoot)
                            {
                                cJSON_AddNumberToObject(newRoot, "maxChapters", totalChapters);
                                cJSON_AddNumberToObject(newRoot, "downloadedChapters", downloadedChapters);

                                char *jsonStr = cJSON_PrintUnformatted(newRoot);
                                if (jsonStr)
                                {
                                    File ctxWrite = SD_MMC.open(path, FILE_WRITE);
                                    if (ctxWrite)
                                    {
                                        ctxWrite.print(jsonStr);
                                        ctxWrite.close();
                                        ESP_LOGI(TAG, "ctx.json recreated with %d chapters.", totalChapters);
                                    }
                                    free(jsonStr);
                                }
                                cJSON_Delete(newRoot);
                            }
                        }
                    }
                    else
                    {
                        ESP_LOGE(TAG, "Failed to parse ctx.json. Deleting file and retrying...");
                        SD_MMC.remove(path);
                        proceedDownload = true;
                    }
                }
                else
                {
                    ctxFile.close();
                }
            }
            else
            {
                ctxFile.close();
            }
        }
    }
    else
    {
        ESP_LOGI(TAG, "ctx.json not found, creating new context...");
        char card_rfid[20] = {0};
        snprintf(card_rfid, sizeof(card_rfid), "%" PRIu64, dwnlobj.rfid);

        totalChapters = ad_getTotalChapters(card_rfid);
        downloadedChapters = 0;

        cJSON *root = cJSON_CreateObject();
        if (root)
        {
            cJSON_AddNumberToObject(root, "maxChapters", totalChapters);
            cJSON_AddNumberToObject(root, "downloadedChapters", downloadedChapters);

            char *jsonStr = cJSON_PrintUnformatted(root);
            if (jsonStr)
            {
                File ctxWrite = SD_MMC.open(path, FILE_WRITE);
                if (ctxWrite)
                {
                    ctxWrite.print(jsonStr);
                    ctxWrite.close();
                    ESP_LOGI(TAG, "ctx.json created with %d chapters.", totalChapters);
                }
                free(jsonStr);
            }
            cJSON_Delete(root);
        }
    }

    if (proceedDownload)
    {
        ESP_LOGI(TAG, "Starting chapter downloads...");
        for (uint8_t i = downloadedChapters + 1; i <= totalChapters; i++)
        {
            tDwnlObject obj;
            obj.type = E_DWNL_CHAPTER;
            obj.rfid = dwnlobj.rfid;
            obj.chapter = i;
            snprintf(obj.url, sizeof(obj.url), "%s/%" PRIu64 "/%02d.mp3", PRJ_CONFIG_AUDIO_CMS_STATIC_LINK_HEADER, dwnlobj.rfid, i);
            obj.valid = false;
            audioDownloader_downloadThis(obj);
        }
    }
}

static uint64_t am_readLastUpdatedTime(const char *filePath, const char *key)
{
    if (SD_MMC.exists(filePath))
    {
        File file = SD_MMC.open(filePath, "r");
        if (!file)
        {
            ESP_LOGE(TAG, "Failed to open file!");
            return 0;
        }
        size_t fileSize = file.size();
        if (fileSize == 0)
        {
            ESP_LOGE(TAG, "Empty file!");
            file.close();
            return 0;
        }
        char *jsonBuffer = (char *)malloc(fileSize + 1);
        if (!jsonBuffer)
        {
            ESP_LOGE(TAG, "Memory allocation failed!");
            file.close();
            return 0;
        }

        file.readBytes(jsonBuffer, fileSize);
        jsonBuffer[fileSize] = '\0'; // Ensure null termination
        file.close();

        // Parse JSON
        cJSON *json = cJSON_Parse(jsonBuffer);
        free(jsonBuffer); // Free buffer after parsing
        if (!json)
        {
            ESP_LOGE(TAG, "Failed to parse JSON!");
            return 0;
        }
        // Extract uint64_t value
        cJSON *item = cJSON_GetObjectItemCaseSensitive(json, key);
        uint64_t value = 0;
        if (cJSON_IsNumber(item))
        {
            value = (uint64_t)item->valuedouble; // Ensure correct type handling
        }
        else
        {
            ESP_LOGE(TAG, "Key not found or not a number!");
        }

        cJSON_Delete(json); // Free memory
        return value;
    }
    else
    {
        return 0;
    }
}

static bool am_writeLastUpdateTime(const char *filePath, const char *key, uint64_t value)
{
    // Create JSON object
    cJSON *json = cJSON_CreateObject();
    if (!json)
    {
        ESP_LOGE(TAG, "Failed to create JSON object!");
        return false;
    }

    // Add uint64_t value to JSON
    cJSON_AddNumberToObject(json, key, (double)value);

    // Convert JSON object to string
    char *jsonString = cJSON_Print(json);
    if (!jsonString)
    {
        ESP_LOGE(TAG, "Failed to serialize JSON!");
        cJSON_Delete(json);
        return false;
    }

    // Write to SD file
    File file = SD_MMC.open(filePath, "w", true);
    if (!file)
    {
        ESP_LOGE(TAG, "Failed to open file for writing!");
        free(jsonString);
        cJSON_Delete(json);
        return false;
    }

    file.print(jsonString);
    file.close();

    // Cleanup
    free(jsonString);
    cJSON_Delete(json);

    return true;
}

static void ad_dwnlIntrFolder(void)
{
    char card_rfid[] = "";
    snprintf(card_rfid, 15, "%" PRIu64, dwnlobj.rfid);
    dwnlobj.last_update_ts = am_readLastUpdatedTime("/intr/sys/ctx.json", "last_updated_time");
    ESP_LOGI(TAG, "Last Updated Time: %" PRIu64, dwnlobj.last_update_ts);
    ESP_LOGI(TAG, "Starting download of files for internal files");
    // Get the number of chapters
    uint8_t chapters = ad_getTotalChapters(card_rfid);
    if (dwnlobj.last_update_ts >= dwnlobj.updated_at_ts && dwnlobj.rfid == PRJ_CONFIG_INTR_SYS_TAG_ID)
    {
        ESP_LOGW(TAG, "Internal files download not needed, breaking");
        return;
    }
    for (uint8_t i = 1; i <= chapters; i++)
    {
        tDwnlObject obj;
        obj.type = E_DWNL_CHAPTER;
        obj.rfid = dwnlobj.rfid;
        obj.chapter = i;
        snprintf(obj.url, sizeof(obj.url), "%s/%" PRIu64 "/%02d.mp3", PRJ_CONFIG_AUDIO_CMS_STATIC_LINK_HEADER, dwnlobj.rfid, i);
        obj.valid = false;
        audioDownloader_downloadThis(obj);
    }
}

static void ad_downloadReadyTimerCb(TimerHandle_t xTimer)
{
#if PRJ_CONFIG_DOWNLOAD_INTR_FILES == 1
    static uint8_t count = 0;
    if (count == 0 || count >= PRJ_CONFIG_INTR_FILES_CHECK_COUNT)
    {
        ESP_LOGI(TAG, "function Starting download of internal files");
        tDwnlObject obj;
        obj.type = E_DWNL_INTERNAL_FOLDER;
        obj.rfid = PRJ_CONFIG_INTR_SYS_TAG_ID;
        audioDownloader_downloadThis(obj);
        count = 0;
    }
    count++;
    ESP_LOGI(TAG, "function Starting download of internal files");
    tDwnlObject obj;
    obj.type = E_DWNL_INTERNAL_FOLDER;
    obj.rfid = PRJ_CONFIG_INTR_SYS_TAG_ID;
    audioDownloader_downloadThis(obj);
#endif
    audioSm_setReadyToDownload(true);
}

static void dwnl_task(void *pvParameters)
{
    // init queues
    uint16_t taskDelay = PRJ_CONFIG_AUDIO_DOWNLOADER_DELAY;
    uint32_t readyDelay = PRJ_CONFIG_AUDIO_DOWNLOADER_WAIT_TIME;
    _downloadQ = xQueueCreate(DWNL_QUEUE_SIZE, sizeof(tDwnlObject));
    if (_downloadQ != NULL)
    {
        ESP_LOGI(TAG, "Downloader is starting...");
        while (true)
        {
            vTaskDelay(pdMS_TO_TICKS(taskDelay));
            if (wifiSm_getState() != E_WIFI_STATE_CONNECTED)
            {
                continue;
            }
            if (systemSm_getScene() == E_SCENE_ID_IDLE)
            {
                // if no freertos timer running for download check, start a timer
                if (_downloadReadyTimer == NULL)
                {
                    ESP_LOGI(TAG, "Starting a download ready timer");
                    _downloadReadyTimer = xTimerCreate("downloadreadytimer", pdMS_TO_TICKS(readyDelay), pdTRUE, (void *)0, ad_downloadReadyTimerCb);
                    xTimerStart(_downloadReadyTimer, 0);
                }
            }
            else
            {
                // stop the timer if running
                if (_downloadReadyTimer != NULL)
                {
                    if (xTimerIsTimerActive(_downloadReadyTimer) == pdTRUE)
                    {
                        ESP_LOGI(TAG, "Stopping the download ready timer");
                        xTimerStop(_downloadReadyTimer, 0);
                        _downloadReadyTimer = NULL;
                        audioSm_setReadyToDownload(false);
                    }
                }
            }
            if (audioSm_isReadyToDownload() == true && systemSm_getScene() == E_SCENE_ID_IDLE)
            {
                memset(dwnlobj.url, 0x00, sizeof(dwnlobj.url));
                if (xQueueReceive(_downloadQ, &dwnlobj, 10) == pdPASS)
                {
                    if (dwnlobj.rfid == PRJ_CONFIG_RADIO_TAG_ID || dwnlobj.rfid == PRJ_CONFIG_SLEEP_SOUND_TAG)
                    {
                        // do not download
                        continue;
                    }
                    switch (dwnlobj.type)
                    {
                    case E_DWNL_CHAPTER:
                    {
                        ad_dwnlChapter();
                    }
                    break;
                    case E_DWNL_FOLDER:
                    {
                        ad_dwnlFolder();
                    }
                    break;
                    case E_DWNL_INTERNAL_FOLDER:
                    {
                        ESP_LOGI(TAG, "case Starting download of internal files");
                        ad_dwnlIntrFolder();
                        am_writeLastUpdateTime("/intr/sys/ctx.json", "last_updated_time", dwnlobj.updated_at_ts);
                    }
                    break;
                    default:
                    {
                        // do nothing
                    }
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
        ESP_LOGE(TAG, "Audio downloader cannot be started");
    }
}

void audioDownloader_init(void)
{
#if PRJ_CONFIG_ENABLE_DOWNLOADER == 1
    // init task
    // run tasks
    xTaskCreatePinnedToCore(dwnl_task, "dwnl", 8192, NULL, 5, NULL, 0);
#endif
}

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
        ESP_LOGI(TAG, "%s", msg);
        // displayManager_displayFrame(E_DISP_FRAME_AUDIO_DOWNLOAD);
    }
    return ret;
}
