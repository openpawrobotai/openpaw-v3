/**
 ********************************************************************************
 * @file        audio_app.cpp
 * @ingroup     components
 * @brief       Audio application for the system
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 ********************************************************************************
 */

#include <esp_log.h>
#include "audio_manager.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "Audio.h"
#include "model.h"
#include "SD_MMC.h"
#include "prj_config.h"
#include "Arduino.h"
#include "sd_card.h"
#include "sm_notification.h"
#include "play_messages.h"
#include "audio_downloader.h"
#include "logger.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"
#include "display_manager.h"

#define AUDIO_MANAGER_QUEUE_SIZE 10
#define MAX_HTTP_OUTPUT_BUFFER 1024

#define MIN(a, b) ((a) < (b) ? (a) : (b))
static void leftButtonCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
static void rightButtonCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
static void playNextCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);

static const char TAG[] = "audio-man";
static struct audioMessage audioTxMessage, audioRxMessage;

static void volumeChangedCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
static void chapterChangedCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
static void pauseResumeCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
static void rfidAvailableCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
static void wifiStateCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
static void batteryLowAlert(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);

// In your audio state management (e.g., audio_sm.h or where audioSm_ state is defined)
extern RTC_NOINIT_ATTR bool audioSm_streamingFailedSpecialTag;

volatile static bool paused =false;
// Add getter and setter function declarations
bool audioSm_isStreamingFailedSpecialTag(void);
void audioSm_setStreamingFailedSpecialTag(bool state);

// In audio_app.cpp (or audio_sm.cpp) implement the getter/setter
RTC_NOINIT_ATTR bool audioSm_streamingFailedSpecialTag = false; // Initialize (usually done by RTC_NOINIT_ATTR, but explicit is clear)

bool audioSm_isStreamingFailedSpecialTag(void)
{
    return audioSm_streamingFailedSpecialTag;
}

void audioSm_setStreamingFailedSpecialTag(bool state)
{
    audioSm_streamingFailedSpecialTag = state;
}

QueueHandle_t audioSetQueue = NULL;
QueueHandle_t audioGetQueue = NULL;
static char audio_url[512] = {0};
static TimerHandle_t debounceTimer = NULL;
esp_http_client_handle_t _httpClient = NULL;

RTC_NOINIT_ATTR bool oobState = false;
RTC_NOINIT_ATTR bool wifiConnectOnce = false;

static audioMessage transmitReceive(audioMessage msg)
{
    if (xQueueSend(audioSetQueue, &msg, pdMS_TO_TICKS(100)) != pdPASS)
    {
        ESP_LOGW(TAG, "Failed to send message to audio queue");

        // Construct a failure response with same cmd
        audioMessage failResponse = {
            .cmd = msg.cmd,
            .txt = NULL,
            .value = 0,
            .ret = 0};
        return failResponse;
    }

    if (xQueueReceive(audioGetQueue, &audioRxMessage, portMAX_DELAY) == pdPASS)
    {
        if (msg.cmd != audioRxMessage.cmd)
        {
            ESP_LOGW(TAG, "Mismatched command in audio response");
        }
    }

    return audioRxMessage;
}

static esp_err_t createQueues(void)
{
    audioSetQueue = xQueueCreate(AUDIO_MANAGER_QUEUE_SIZE, sizeof(struct audioMessage));
    audioGetQueue = xQueueCreate(AUDIO_MANAGER_QUEUE_SIZE, sizeof(struct audioMessage));
    if (!audioSetQueue || !audioGetQueue)
    {
        ESP_LOGE(TAG, "Queue creation failed");
        return ESP_FAIL;
    }
    return ESP_OK;
}

static bool am_parseResponse(char *data, size_t data_len)
{
    ESP_LOGD(TAG, "Data\n%s", data);
    bool ret = false;
    if (_httpClient == NULL)
    {
        ESP_LOGE(TAG, "HTTP client is NULL, not parsing");
        return ret;
    }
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
        logger_putStringLog("This card is invalid");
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
            audioSm_setMaxChapters((uint8_t)size_obj->valuedouble);
            // Get the "url" value
            cJSON *chapters = cJSON_GetObjectItem(json_data, "chapters");
            if (chapters == NULL)
            {
                ESP_LOGE(TAG, "Missing 'chapters' object in JSON\n");
                ret = false;
                goto end;
            }

            cJSON *audio = cJSON_GetObjectItem(chapters, "audio");
            if (audio == NULL)
            {
                ESP_LOGE(TAG, "Missing 'audio' object in chapters\n");
                ret = false;
                goto end;
            }

            cJSON *url_obj = cJSON_GetObjectItem(audio, "url");
            if (cJSON_IsString(url_obj))
            {
                ESP_LOGI(TAG, "Audio URL found %s", url_obj->valuestring);
                memcpy(audio_url, url_obj->valuestring, strlen(url_obj->valuestring));
                ret = true;
                goto end;
            }
            if (audioSm_getMaxChapters() == 1)
            {
                sm_notificationDeregister(SM_NOTIFICATION_CHAPTER, chapterChangedCb);
            }
        }
        else
        {
            ESP_LOGE(TAG, "Failure received from device hub");
            logger_putStringLog("This card is invalid");
            ret = false;
        }
    }
end:
    cJSON_Delete(json);
    return ret;
}

static esp_err_t _http_event_handler(esp_http_client_event_t *evt)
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
        am_parseResponse(output_buffer, output_len);
        if (output_buffer != NULL)
        {
            free(output_buffer);
            output_buffer = NULL;
        }
        output_len = 0;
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

static bool am_getCdnLink(const char *rfid, uint8_t chapter)
{
    ESP_LOGD(TAG, "Getting CDN link!!");
    char _url[256] = {0x00};
    strcat(_url, PRJ_CONFIG_CMS_URL);
    strcat(_url, "/api/v1/program/getchapter/");
    if (chapter > audioSm_getMaxChapters())
    {
        chapter = 1;
        audioSm_resetChapter();
    }
    char album[] = "";
    snprintf(album, 20, "%s/%02d", rfid, chapter);
    strcat(_url, album);
    strcat(_url, "?app_id=");
    strcat(_url, PRJ_CONFIG_CMS_APP_ID);
    strcat(_url, "&apikey=");
    strcat(_url, PRJ_CONFIG_CMS_API_KEY);

    ESP_LOGD(TAG, "GET URL: %s", _url);

    bool ret = false;
    esp_http_client_config_t config = {
        .url = _url,
        .method = HTTP_METHOD_GET,
        .event_handler = _http_event_handler,
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
        .buffer_size = 4096,
        .buffer_size_tx = 4096,
        .crt_bundle_attach = esp_crt_bundle_attach, // Attach the certificate bundle
    };
    _httpClient = esp_http_client_init(&config);

    esp_err_t err = esp_http_client_perform(_httpClient);
    if (err == ESP_OK)
    {
        ESP_LOGI(TAG, "HTTP GET Status = %d, content_length = %" PRId64,
                 esp_http_client_get_status_code(_httpClient),
                 esp_http_client_get_content_length(_httpClient));
        ret = true;
    }
    else
    {
        ESP_LOGE(TAG, "HTTP GET request failed: %s", esp_err_to_name(err));
        logger_putStringLog("Problem connecting to CMS");
        ret = false;
    }
    if (_httpClient != NULL)
    {
        esp_http_client_cleanup(_httpClient);
        _httpClient = NULL;
    }

    return ret;
}

void am_readContext(uint64_t rfid)
{
    ESP_LOGI(TAG, "read context");
    if (audioSm_getLastRfid() != PRJ_CONFIG_RADIO_TAG_ID || audioSm_getLastRfid() != PRJ_CONFIG_SLEEP_SOUND_TAG)
    {
        char filename[50];
        snprintf(filename, 50, "/dwnl/%" PRIu64 "/ctx.json", rfid);
        if (SD_MMC.exists(filename))
        {
            File file = SD_MMC.open(filename);
            uint8_t buffer[256];
            size_t len = file.size();
            file.read(buffer, len);
            buffer[len] = '\0';
            file.close();

            cJSON *root = cJSON_Parse((char *)buffer);
            if (root == NULL)
            {
                ESP_LOGI(TAG, "Context JSON parsing failed!");
                return;
            }

            // Extract values
            cJSON *lastChapterItem = cJSON_GetObjectItemCaseSensitive(root, "lastChapter");
            if (lastChapterItem != NULL)
            {
                audioSm_setPlayingChapterNum((uint8_t)lastChapterItem->valueint);
                audioSm_setSelectedChapterNum((uint8_t)lastChapterItem->valueint);
            }

            cJSON *seekItem = cJSON_GetObjectItemCaseSensitive(root, "seek");
            if (seekItem != NULL)
            {
                audioSm_setSeek((uint32_t)seekItem->valueint);
            }

            cJSON *maxChaptersItem = cJSON_GetObjectItemCaseSensitive(root, "maxChapters");
            if (maxChaptersItem != NULL)
            {
                audioSm_setMaxChapters((uint8_t)maxChaptersItem->valueint);
            }

            // Free the JSON object
            cJSON_Delete(root);
            if (audioSm_getChapterSelected() > 1 || audioSm_getSeek() > 0)
            {
                audioSm_setResume(true);
            }
        }
        else
        {
             ESP_LOGI(TAG, "reset_chapter_called");
            // safe to reset it to start from start
            audioSm_resetChapter();
            audioSm_resetSeek();
        }
    }
}

void am_saveContext(void)
{
    if (audioSm_getLastRfid() != PRJ_CONFIG_RADIO_TAG_ID || audioSm_getLastRfid() != PRJ_CONFIG_SLEEP_SOUND_TAG)
    {
        audioManager_getSeek();
        // Create JSON object
        cJSON *root = cJSON_CreateObject();
        cJSON_AddNumberToObject(root, "lastChapter", audioSm_getChapterPlaying());
        cJSON_AddNumberToObject(root, "seek", audioSm_getSeek());
        cJSON_AddNumberToObject(root, "maxChapters", audioSm_getMaxChapters());

        // Convert JSON object to string
        char *jsonString = cJSON_Print(root);

        char filename[50];
        snprintf(filename, 50, "/dwnl/%" PRIu64 "/ctx.json", audioSm_getLastRfid());
        // Open file for writing, overwriting if exists
        File file = SD_MMC.open(filename, FILE_WRITE, true);
        if (file)
        {
            file.print(jsonString);
            file.close();
            ESP_LOGI(TAG, "Context JSON file written successfully!");
        }
        else
        {
            ESP_LOGE(TAG, "Error ctx opening file for writing");
        }

        // Free JSON object and string
        cJSON_Delete(root);
        cJSON_free(jsonString);
    }
}

static void audioTask(void *parameter)
{
    struct audioMessage audioRxTaskMessage;
    struct audioMessage audioTxTaskMessage;
    static Audio audioStatic;
    Audio *audio = &audioStatic;
    audio->setAudioTaskCore(1);
    if (!audioSetQueue || !audioGetQueue)
    {
        ESP_LOGE(TAG, "queues are not initialized");
        systemSm_setSysError(E_SYS_ERR_AUDIO_INIT_FAILED);
        while (true)
        {
            ;
        } // endless loop
    }

    // start with 44100 and 16bit audio
    audio->setPinout(PRJ_CONFIG_AUDIO_BCLK,
                     PRJ_CONFIG_AUDIO_WS,
                     PRJ_CONFIG_AUDIO_DOUT);
    // Set base as medium volume
    audio->setVolume(audioSm_getVolume()); // 0...21
#if PRJ_CONFIG_AUDIO_FORCE_MONO == 1
    audio->forceMono(true);
#endif
    sm_notificationRegister(SM_NOTIFICATION_VOLUME, volumeChangedCb);
    sm_notificationRegister(SM_NOTIFICATION_RFID_AVAILABLE, rfidAvailableCb);
    sm_notificationRegister(SM_NOTIFICATION_WIFI_STATE, wifiStateCb);
    sm_notificationRegister(SM_NOTIFICATION_BATTERY_LOW, batteryLowAlert);

    while (true)
    {
        if (xQueueReceive(audioSetQueue, &audioRxTaskMessage, 1) == pdPASS)
        {
            switch (audioRxTaskMessage.cmd)
            {
            case SET_VOLUME:
            {
                audioTxTaskMessage.cmd = SET_VOLUME;
                audio->setVolume(audioRxTaskMessage.value);
                audioTxTaskMessage.ret = 1;
                xQueueSend(audioGetQueue, &audioTxTaskMessage, pdMS_TO_TICKS(100));
            }
            break;
            case CONNECTTOHOST:
            {
                audioSm_setPlaying(true);
                audioTxTaskMessage.cmd = CONNECTTOHOST;
                audioTxTaskMessage.ret = audio->connecttohost(audioRxTaskMessage.txt);
                xQueueSend(audioGetQueue, &audioTxTaskMessage, pdMS_TO_TICKS(100));
            }
            break;
            case CONNECTTOSPEECH:
            {
                audioSm_setPlaying(true);
                audioTxTaskMessage.cmd = CONNECTTOSPEECH;
                audioTxTaskMessage.ret = audio->connecttospeech(audioRxTaskMessage.txt, "en");
                xQueueSend(audioGetQueue, &audioTxTaskMessage, pdMS_TO_TICKS(100));
            }
            break;
            case PLAY_AND_WAIT:
            {
                audioTxTaskMessage.cmd = PLAY_AND_WAIT;
                if (SD_MMC.exists(audioRxTaskMessage.txt))
                {
                    ESP_LOGI(TAG, "Async Play: %s", audioRxTaskMessage.txt);
                    audio->connecttoFS(SD_MMC, audioRxTaskMessage.txt, -1);
                    audioTxTaskMessage.ret = 1;
                    xQueueSend(audioGetQueue, &audioTxTaskMessage, pdMS_TO_TICKS(100));
                    audioSm_setPlaying(true);
                    // Loop until playback completes
                    TickType_t start = xTaskGetTickCount();
                    TickType_t timeout = pdMS_TO_TICKS(7000); // 7 seconds

                    while (audio->isRunning())
                    {
                        audio->loop();
                        vTaskDelay(pdMS_TO_TICKS(1));

                        if ((xTaskGetTickCount() - start) > timeout)
                        {
                            ESP_LOGW(TAG, "PLAY_AND_WAIT Timeout after 7 seconds");
                            break;
                        }
                    }
                }
                else
                {
                    audioSm_setPlaying(false);
                    ESP_LOGW(TAG, "Message file missing: %s", audioRxTaskMessage.txt);
                    audioTxTaskMessage.ret = 0;
                    xQueueSend(audioGetQueue, &audioTxTaskMessage, pdMS_TO_TICKS(100));
                }
            }
            break;
            case CONNECTTOSD:
            {
                audioSm_setPlaying(true);
                audioTxTaskMessage.cmd = CONNECTTOSD;
                int32_t seek = -1;
                // if(audioSm_isPlayingTrack())
                // {
                //     seek = (int32_t)audioSm_getSeek();
                //     ESP_LOGI(TAG, "Starting from seek %" PRIu32, seek);
                //     audioSm_resetSeek();
                // }
                audioTxTaskMessage.ret = audio->connecttoFS(SD_MMC, audioRxTaskMessage.txt, seek);
                xQueueSend(audioGetQueue, &audioTxTaskMessage, pdMS_TO_TICKS(100));
            }
            break;
            case GET_VOLUME:
            {
                audioTxTaskMessage.cmd = GET_VOLUME;
                audioTxTaskMessage.ret = audio->getVolume();
                xQueueSend(audioGetQueue, &audioTxTaskMessage, pdMS_TO_TICKS(100));
            }
            break;
            case PAUSE_PLAY:
            {
                audioTxTaskMessage.cmd = PAUSE_PLAY;
                audio->pauseResume();
                audioTxTaskMessage.ret = 1;
                audioSm_setPlaying(!audioTxTaskMessage.value);
                xQueueSend(audioGetQueue, &audioTxTaskMessage, pdMS_TO_TICKS(100));
            }
            break;
            case GET_SET_SEEK:
            {
                audioTxTaskMessage.cmd = GET_SET_SEEK;
                audioTxTaskMessage.ret = 1;
                audioSm_setSeek(audio->getFilePos());
                xQueueSend(audioGetQueue, &audioTxTaskMessage, pdMS_TO_TICKS(100));
            }
            break;
            case STOP:
            {
                audioSm_setPlaying(false);
                audioTxTaskMessage.cmd = STOP;
                audio->stopSong();
                audioTxTaskMessage.ret = 1;
                xQueueSend(audioGetQueue, &audioTxTaskMessage, pdMS_TO_TICKS(100));
            }
            break;
            case CONNECTTOPRIVHOST:
            {
                audioTxTaskMessage.cmd = CONNECTTOPRIVHOST;
                memset(audio_url, 0x00, sizeof(audio_url));
                audioTxTaskMessage.ret = am_getCdnLink(audioRxTaskMessage.txt, audioRxTaskMessage.value);
                xQueueSend(audioGetQueue, &audioTxTaskMessage, pdMS_TO_TICKS(100));
            }
            break;
            default:
            {
                ESP_LOGI(TAG, "wrong message on queue");
            }
            break;
            }
        }
        audio->loop();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

bool audioManager_pauseResume(bool pause)
{
    audioTxMessage.cmd = PAUSE_PLAY;
    audioTxMessage.value = pause;
    audioMessage RX = transmitReceive(audioTxMessage);
    return RX.ret;
}

bool audioManager_getSeek(void)
{
    audioTxMessage.cmd = GET_SET_SEEK;
    audioMessage RX = transmitReceive(audioTxMessage);
    return RX.ret;
}

bool audioManager_stopSong(void)
{
    audioTxMessage.cmd = STOP;
    audioMessage RX = transmitReceive(audioTxMessage);
    return RX.ret;
}

bool audioManager_setVolume(uint8_t vol)
{
    audioTxMessage.cmd = SET_VOLUME;
    audioTxMessage.value = vol;
    audioMessage RX = transmitReceive(audioTxMessage);
    return RX.ret;
}

uint8_t audioManager_getVolume(void)
{
    audioTxMessage.cmd = GET_VOLUME;
    audioMessage RX = transmitReceive(audioTxMessage);
    return RX.ret;
}

bool audioManager_playStream(const char *host)
{
    audioTxMessage.cmd = CONNECTTOHOST;
    audioTxMessage.txt = host;
    audioMessage RX = transmitReceive(audioTxMessage);
    return RX.ret;
}

bool audioManager_playFile(const char *filename)
{
    if (SD_MMC.exists(filename))
    {
        ESP_LOGI(TAG, "Playing file %s", filename);
        audioTxMessage.cmd = CONNECTTOSD;
        audioTxMessage.txt = filename;
        audioMessage RX = transmitReceive(audioTxMessage);
        return RX.ret;
    }
    else
    {
        ESP_LOGW(TAG, "file %s does not exist, skipping!!!", filename);
        return false;
    }
}

bool audioManager_playPrivStream(const char *card_rfid, uint8_t chapter)
{
    audioTxMessage.cmd = CONNECTTOPRIVHOST;
    audioTxMessage.txt = card_rfid;
    audioTxMessage.value = chapter;
    audioMessage RX = transmitReceive(audioTxMessage);
    return RX.ret;
}

static bool audioManager_streamFile(uint64_t rfid, uint8_t chapter)
{
    // Defend against RSA resource bug: wait after WiFi/AP changes before starting SSL/TLS
    vTaskDelay(pdMS_TO_TICKS(300));   // <-- PATCH: 300-500ms settles lwIP/TLS/RSA hardware
    
        // Defensive full cleanup before new stream
        audioManager_stopSong();
        if (_httpClient != NULL) {
            esp_http_client_cleanup(_httpClient);
            _httpClient = NULL;
        }
        audioSm_setPlaying(false);
        audioSm_setPlayingTrack(false);
        audioSm_setError(false);
        audioSm_setPaused(false);

    bool ret = false;

    if (!rfidSm_isTagAvailable())
    {
        return false;
    }

    char audio_url[512] = {0}; // Increased buffer size to 512 for longer URLs if needed

    if (rfid == PRJ_CONFIG_RADIO_TAG_ID)
    {
        // Use dynamic radio stream URL
        snprintf(audio_url, sizeof(audio_url),
                 "%s/%d", PRJ_CONFIG_AUDIO_RADIO_STATIC_LINK_HEADER, chapter);
    }
    else if (rfid == PRJ_CONFIG_SLEEP_SOUND_TAG)
    {
        // Use sleep playlist link
        snprintf(audio_url, sizeof(audio_url),
                 "%s/%d", PRJ_CONFIG_AUDIO_SLEEP_API, chapter);
    }
    else
    {
        // Use static CMS link
        snprintf(audio_url, sizeof(audio_url),
                 "%s/%" PRIu64 "/%02d.mp3", PRJ_CONFIG_AUDIO_CMS_STATIC_LINK_HEADER,
                 rfid, chapter);
    }

    ESP_LOGI(TAG, "Generated stream URL: %s", audio_url);

    if (rfidSm_isTagAvailable())
    {
        if (strcmp(audio_url, "") != 0)
        {
            audioSm_setPlayingTrack(false);

#if PRJ_CONFIG_PLAY_CHAPTER_HEADER == 1
            playMessage_chapter(chapter);
            while (audioSm_isPlaying())
            {
                vTaskDelay(pdMS_TO_TICKS(500));
            }
#endif
            // Play the generated stream URL
            audioSm_setPlayingTrack(true);
            ret = audioManager_playStream(audio_url);
        }

        if (!ret)
        {
            if (rfidSm_isTagAvailable())
            {
                playMessage_errorPlayingAudio();
                audioSm_setPlayingTrack(false);
                // rfidSm_tagAvailable(false);
                // rfidSm_setCurrentTag(0);
                logger_putStringLog("Error playing audio from CMS");
            }
        }
        else
        {
            // Schedule download only for non-radio tags
            if (rfid != PRJ_CONFIG_RADIO_TAG_ID && rfid != PRJ_CONFIG_SLEEP_SOUND_TAG)
            {
                ESP_LOGI(TAG, "Scheduling download for all files in %" PRIu64, rfid);
                tDwnlObject obj;
                obj.type = E_DWNL_FOLDER;
                obj.rfid = rfid;
                audioDownloader_downloadThis(obj);
            }
        }
    }
    return ret;
}

bool audioManager_playSpeech(const char *speech)
{
#if PRJ_CONFIG_AUDIO_TTS_ENABLE == 1
    // this is only possible with wifi connected
    if (E_WIFI_STATE_CONNECTED == wifiSm_getState())
    {
        audioTxMessage.cmd = CONNECTTOSPEECH;
        audioTxMessage.txt = speech;
        audioMessage RX = transmitReceive(audioTxMessage);
        return RX.ret;
    }
    else
    {
        return false;
    }
#else
    return false;
#endif // PRJ_CONFIG_AUDIO_TTS_ENABLE
}

bool audioManager_playBlockingFile(const char *filename)
{
    audioTxMessage.cmd = PLAY_AND_WAIT;
    audioTxMessage.txt = filename;
    audioMessage RX = transmitReceive(audioTxMessage);
    return RX.ret;
}

static uint8_t am_checkHowManyChaptersLocal(uint64_t folder)
{
    char foldername[50] = {0};
    snprintf(foldername, 50, "/dwnl/%" PRIu64 "/", folder);
    char ctxFilename[50] = {0};
    snprintf(ctxFilename, 50, "/dwnl/%" PRIu64 "/ctx.json", folder);
    uint8_t chaps = sd_card_listDir(foldername, false);
    if (SD_MMC.exists(ctxFilename))
    {
        chaps = chaps - 1;
    }

    audioSm_setMaxChapters(chaps);
    return chaps;
}

static bool am_checkHowManyChaptersCMS(uint64_t folder)
{
    char url[128] = {0x00};
    snprintf(url, sizeof(url), "%s/%" PRIu64, PRJ_CONFIG_AUDIO_CHAPTERS_API, folder);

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
        return false;
    }

    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to open HTTP connection: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return false;
    }

    int content_length = esp_http_client_fetch_headers(client);
    if (content_length <= 0)
    {
        ESP_LOGE(TAG, "Failed to fetch headers or empty content");
        esp_http_client_cleanup(client);
        return false;
    }

    ESP_LOGD(TAG, "Content length: %d", content_length);

    char *buffer = (char *)malloc(content_length + 1);
    if (!buffer)
    {
        ESP_LOGE(TAG, "Memory allocation failed");
        esp_http_client_cleanup(client);
        return false;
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
        return false;
    }

    cJSON *root = cJSON_Parse(buffer);
    free(buffer);

    if (!root)
    {
        ESP_LOGE(TAG, "Failed to parse JSON");
        return false;
    }

    cJSON *data = cJSON_GetObjectItem(root, "data");
    bool result = false;

    if (cJSON_IsObject(data))
    {
        cJSON *chaptersCount = cJSON_GetObjectItem(data, "chaptersCount");
        cJSON *updatedAt = cJSON_GetObjectItem(data, "updatedAt");

        if (cJSON_IsNumber(chaptersCount) && chaptersCount->valueint > 0)
        {
            audioSm_setMaxChapters((uint8_t)chaptersCount->valueint);
            ESP_LOGI(TAG, "chaptersCount in response for folder %d", (uint8_t)chaptersCount->valueint);
            if ((uint8_t)chaptersCount->valueint == 1)
            {
                sm_notificationDeregister(SM_NOTIFICATION_CHAPTER, chapterChangedCb);
            }
            result = true;

            if (cJSON_IsNumber(updatedAt))
            {
                ESP_LOGD(TAG, "UpdatedAt: %" PRId64, (int64_t)updatedAt->valuedouble);
            }
        }
        else
        {
            ESP_LOGE(TAG, "Invalid or missing 'chaptersCount' in response for folder %" PRIu64, folder);
        }
    }
    else
    {
        ESP_LOGE(TAG, "'data' is not an object in JSON response");
    }

    cJSON_Delete(root);
    return result;
}

void audioManager_playFromFolder(uint64_t folder)
{
    audioSm_setPlayingTrack(false);
    char filename[50] = {0};
    snprintf(filename, 50, "/dwnl/%" PRIu64 "/%02d.mp3", folder, 1);
    if (!SD_MMC.exists(filename))
    {
        // stream from online
        if (E_WIFI_STATE_CONNECTED == wifiSm_getState())
        {
            // play from stream
            audioManager_streamFile(folder, 1);
        }
        else
        {
            // play error message
            // playMessage_errorPlayingAudio();
            playMessage_internetNotConnected();
            audioSm_setPlayingTrack(false);
            // rfidSm_tagAvailable(false);
            // rfidSm_setCurrentTag(0);
        }
    }
    else
    {
#if PRJ_CONFIG_PLAY_CHAPTER_HEADER == 1
        playMessage_chapter(1);
#endif
        if (am_checkHowManyChaptersLocal(folder) == 1)
        {
            sm_notificationDeregister(SM_NOTIFICATION_CHAPTER, chapterChangedCb);
        }
        audioSm_setPlayingTrack(true);
        audioManager_playFile(filename);
    }
}

/**
 * @brief Check if a JSON file has matching 'maxChapters' and 'downloadedChapters'
 *
 * @param filename Path to the JSON file (relative path on SD_MMC)
 * @return true if streaming online should proceed, false if already complete
 */
static bool checkChapterDownloadStatus(const char *filename)
{
    bool playOnline = true;
    File file = SD_MMC.open(filename, FILE_READ);
    if (!file)
    {
        ESP_LOGE(TAG, "Failed to open file: %s", filename);
        return true; // play online instead
    }

    size_t length = file.size();
    if (length == 0)
    {
        ESP_LOGE(TAG, "Empty file: %s", filename);
        file.close();
        return true;
    }

    // Allocate buffer
    char *buffer = (char *)malloc(length + 1);
    if (!buffer)
    {
        ESP_LOGE(TAG, "Memory allocation failed");
        file.close();
        return true;
    }

    file.readBytes(buffer, length);
    buffer[length] = '\0'; // Null-terminate
    file.close();

    // Parse JSON
    cJSON *root = cJSON_Parse(buffer);
    free(buffer);

    if (!root)
    {
        ESP_LOGE(TAG, "Failed to parse ctx JSON, %s", filename);
        return true;
    }

    cJSON *maxChapters = cJSON_GetObjectItem(root, "maxChapters");
    cJSON *downloadedChapters = cJSON_GetObjectItem(root, "downloadedChapters");

    if (cJSON_IsNumber(maxChapters) && cJSON_IsNumber(downloadedChapters))
    {
        if (maxChapters->valueint == downloadedChapters->valueint)
        {
            ESP_LOGI(TAG, "All chapters downloaded in %s", filename);
            playOnline = false;
        }
    }
    else
    {
        ESP_LOGW(TAG, "maxChapters or downloadedChapters missing or invalid in context file");
    }

    cJSON_Delete(root);
    return playOnline;
}

/**
 * @brief Fetches the online content length for a given RFID and chapter.
 *
 * This function constructs the URL for the audio file and performs an HTTP HEAD
 * request to retrieve the Content-Length header.
 *
 * @param rfid The RFID tag ID.
 * @param chapter The chapter number.
 * @return The content length in bytes, or -1 if an error occurred.
 */
static int64_t getOnlineContentLength(uint64_t rfid, uint8_t chapter) {
    char audio_url_buf[512] = {0};
    // Construct the URL based on RFID and chapter
    if (rfid == PRJ_CONFIG_RADIO_TAG_ID) {
        snprintf(audio_url_buf, sizeof(audio_url_buf), "%s/%d", PRJ_CONFIG_AUDIO_RADIO_STATIC_LINK_HEADER, chapter);
    } else if (rfid == PRJ_CONFIG_SLEEP_SOUND_TAG) {
        snprintf(audio_url_buf, sizeof(audio_url_buf), "%s/%d", PRJ_CONFIG_AUDIO_SLEEP_API, chapter);
    } else {
        snprintf(audio_url_buf, sizeof(audio_url_buf), "%s/%" PRIu64 "/%02d.mp3", PRJ_CONFIG_AUDIO_CMS_STATIC_LINK_HEADER, rfid, chapter);
    }

    esp_http_client_config_t config = {
        .url = audio_url_buf,
        .method = HTTP_METHOD_HEAD,
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        ESP_LOGE(TAG, "Failed to initialize HTTP client for content length check");
        return -1;
    }

    int retries = 3; // Number of retry attempts
    int64_t content_length = -1;

    for (int i = 0; i < retries; i++) {
        esp_err_t err = esp_http_client_perform(client);
        if (err == ESP_OK) {
            content_length = esp_http_client_get_content_length(client);
            ESP_LOGI(TAG, "Online Content-Length for %s: %" PRId64, audio_url_buf, content_length);
            break;
        } else {
            if (i < retries - 1) {
                ESP_LOGW(TAG, "HTTP HEAD request failed (attempt %d/%d): %s. Retrying...", i + 1, retries, esp_err_to_name(err));
                vTaskDelay(pdMS_TO_TICKS(500)); // Wait before retrying
            } else {
                ESP_LOGE(TAG, "HTTP HEAD request failed after %d retries for %s: %s", retries, audio_url_buf, esp_err_to_name(err));
            }
        }
    }

    esp_http_client_cleanup(client);
    return content_length;
}

void audioManager_playChapter(uint8_t chapter)
{
    bool playbackSuccess = false;
    ESP_LOGD(TAG, "Playing chapter %d", chapter);
    uint64_t rfid = rfidSm_getCurrentTag();

    char filename[50] = {0};
#if PRJ_CONFIG_DEV_TEST == 1
    // play from test folder if the rfid is not found
    snprintf(filename, 50, "/dwnl/%" PRIu64 "/%02d.mp3", rfid, 1);
    if (!SD_MMC.exists(filename)) {
        rfid = 999999999999;
    }
    memset(filename, 0x00, sizeof(filename));
#endif
    snprintf(filename, 50, "/dwnl/%" PRIu64 "/%02d.mp3", rfid, chapter);

    audioManager_stopSong();
    bool streamOnlineRequired = false; // Flag to determine if streaming is ultimately needed

    // Defensive cleanup before new stream
    if (_httpClient != NULL) {
        esp_http_client_cleanup(_httpClient);
        _httpClient = NULL;
    }
    // Reset flags for a clean start before trying to play
    audioSm_setPlaying(false);
    audioSm_setPlayingTrack(false);
    audioSm_setError(false);
    audioSm_setPaused(false);


    // 1. Try to play selected chapter locally
    if (SD_MMC.exists(filename)) {
        ESP_LOGI(TAG, "Local file exists: %s", filename);
        if (wifiSm_getState() == E_WIFI_STATE_CONNECTED) {
            // WiFi is connected, perform verification
            File localFile = SD_MMC.open(filename);
            int64_t localFileSize = localFile.size();
            localFile.close(); // Close the file after getting its size

            int64_t onlineFileSize = getOnlineContentLength(rfid, chapter); // New function call

            if (localFileSize != -1 && onlineFileSize != -1 && localFileSize == onlineFileSize) {
                ESP_LOGI(TAG, "Local file size matches online. Playing from local.");
                // Play from local
#if PRJ_CONFIG_PLAY_CHAPTER_HEADER == 1
                playMessage_chapter(chapter);
#endif
                // This CMS check for chapter count is separate from file integrity, so keep it here.
                if(!am_checkHowManyChaptersCMS(rfid)) {
                    if (am_checkHowManyChaptersLocal(rfid) == 1) {
                        sm_notificationDeregister(SM_NOTIFICATION_CHAPTER, chapterChangedCb);
                    }
                } else 
                {
                    // This block was intended to clean up the global _httpClient.
                    // Given that getOnlineContentLength uses a local client, this part
                    // might be less critical here, but keeping it as it was in original logic
                    // for handling connection state after CMS chapter count check.
                    if (_httpClient != NULL) {
                        esp_http_client_cleanup(_httpClient);
                        _httpClient = NULL;
                    }
                    ESP_LOGI(TAG,"WIFI STATUS %d",WiFi.status());
                }
                playbackSuccess = audioManager_playFile(filename);
                audioSm_setPlayingTrack(playbackSuccess);
                ESP_LOGI(TAG, "LogRfid: played rfid=%" PRIu64 " chapter=%u success=%d", rfid, chapter, playbackSuccess);
                logger_putRfid(rfid, chapter);
                // No re-queue for download needed as file is good.
                goto handle_playback_result; // Exit function after local successful playback
            } else {
                ESP_LOGW(TAG, "Local file size (%lld) does NOT match online (%lld) or failed to get online size. Streaming online and re-downloading.", localFileSize, onlineFileSize);
                // Sizes mismatch or failed to get online size, force streaming and re-download
                streamOnlineRequired = true;
                // Delete the corrupted local file
                if (SD_MMC.remove(filename)) {
                    ESP_LOGI(TAG, "Removed corrupted local file: %s", filename);
                } else {
                    ESP_LOGE(TAG, "Failed to remove corrupted local file: %s", filename);
                }
                // Re-queue for download after streaming
                tDwnlObject obj;
                obj.type = E_DWNL_CHAPTER; // Re-download this specific file
                obj.rfid = rfid;
                obj.chapter = chapter;
                audioDownloader_downloadThis(obj); // Re-queue this specific file for download
            }
        } else {
            // WiFi not connected, play from local without verification
            ESP_LOGI(TAG, "WiFi not connected, playing from local without verification.");
#if PRJ_CONFIG_PLAY_CHAPTER_HEADER == 1
            playMessage_chapter(chapter);
#endif
            if (am_checkHowManyChaptersLocal(rfid) == 1) {
                sm_notificationDeregister(SM_NOTIFICATION_CHAPTER, chapterChangedCb);
            }
            playbackSuccess = audioManager_playFile(filename);
            audioSm_setPlayingTrack(playbackSuccess);
            ESP_LOGI(TAG, "LogRfid: played rfid=%" PRIu64 " chapter=%u success=%d", rfid, chapter, playbackSuccess);
            logger_putRfid(rfid, chapter);
            goto handle_playback_result; // Exit function after local successful playback
        }
    } else { // Local file does not exist
        if(!am_checkHowManyChaptersCMS(rfid)) {
            if (am_checkHowManyChaptersLocal(rfid) == 1) {
                sm_notificationDeregister(SM_NOTIFICATION_CHAPTER, chapterChangedCb);
            }
        } else 
        {
            // This block was intended to clean up the global _httpClient.
            // Given that getOnlineContentLength uses a local client, this part
            // might be less critical here, but keeping it as it was in original logic
            // for handling connection state after CMS chapter count check.
            if (_httpClient != NULL) {
                esp_http_client_cleanup(_httpClient);
                _httpClient = NULL;
            }
            ESP_LOGI(TAG,"WIFI STATUS %d",WiFi.status());
        }
        ESP_LOGI(TAG, "Local file does not exist: %s", filename);
        streamOnlineRequired = true; // Streaming is required as local file isn't there
    }


    // 2. If streaming is required (either local file absent or verification failed)
    if (streamOnlineRequired) {
        if ((rfid != PRJ_CONFIG_RADIO_TAG_ID) && (rfid != PRJ_CONFIG_SLEEP_SOUND_TAG)) {
            // Non-special tag: must have internet to stream
            if (wifiSm_getState() == E_WIFI_STATE_CONNECTED) {
                ESP_LOGI(TAG, "Non-special tag, local file absent/corrupted, WiFi connected. Attempting stream.");
                playbackSuccess = audioManager_streamFile(rfid, chapter);
                audioSm_setPlayingTrack(playbackSuccess);
                if (!playbackSuccess) {
                    playMessage_errorPlayingAudio(); // Specific error for streaming failure
                    audioSm_setPlayingTrack(false);
                    logger_putStringLog("Error playing audio from CMS");
                }
                ESP_LOGI(TAG, "LogRfid: streamed rfid=%" PRIu64 " chapter=%u success=%d", rfid, chapter, playbackSuccess);
                logger_putRfid(rfid, chapter);
            } else {
                // No local file and no internet for non-special tag, this is a failure
                playbackSuccess = false; // Explicitly set failure
                playMessage_internetNotConnected(); // Play internet not connected message
                audioSm_setPlayingTrack(false);
                ESP_LOGI(TAG, "LogRfid: online error path (no internet) rfid=0 chapter=0"); // Log with 0,0 for now
            }
        } else {
            // Special tags always attempt to stream if local file not found (which is expected for streams)
            if (wifiSm_getState() == E_WIFI_STATE_CONNECTED) {
                ESP_LOGI(TAG, "Special tag, attempting stream from URL.");
                playbackSuccess = audioManager_streamFile(rfid, chapter);
                audioSm_setPlayingTrack(playbackSuccess);
                if (!playbackSuccess) {
                    ESP_LOGE(TAG, "Streaming failed for special tag (RFID: %" PRIu64 ").", rfid);
                    audioSm_setStreamingFailedSpecialTag(true); // Set the special tag failure flag
                    logger_putRfid(rfid, 0); // Log failure for special tag with chapter 0
                    // Error message will be played by rfidAvailableCb based on this flag
                } else {
                    ESP_LOGI(TAG, "LogRfid: streamed rfid=%" PRIu64 " chapter=%u success=%d", rfid, chapter, playbackSuccess);
                    logger_putRfid(rfid, chapter);
                }
            } else {
                // Special tag, no local file, and no internet is a failure
                playbackSuccess = false; // Explicitly set failure
                playMessage_internetNotConnected(); // Play internet not connected message
                audioSm_setPlayingTrack(false);
                ESP_LOGE(TAG, "Failed to stream radio or sleep sound (RFID: %" PRIu64 ") due to no internet.", rfid);
                audioSm_setStreamingFailedSpecialTag(true); // Set the special tag failure flag
                logger_putRfid(rfid, 0); // Log failure for special tag with chapter 0
            }
        }
    }


handle_playback_result:; // Label for unified failure handling

    // 3. Final playback outcome handling
    if (!playbackSuccess) {
        ESP_LOGE(TAG, "Final playback attempt failed for RFID: %" PRIu64 ", Chapter: %u. Handling failure.", rfid, chapter);

        // Ensure audio is stopped and cleanup is done regardless of failure type
        audioManager_stopSong();
        if (_httpClient != NULL) {
            esp_http_client_cleanup(_httpClient);
            _httpClient = NULL;
        }
        // Reset audio state flags *before* playing the error sound
        audioSm_setPlayingTrack(false); // Indicate main track is not playing
        audioSm_setPaused(false);       // Ensure not in paused state
        audioSm_setPlaying(false);      // Indicate audio output is currently off
        audioSm_setPlayNext(false);     // Crucial: Clear play next flag that might be set by audio_eof

        // Play the general error message if a more specific one wasn't played
        if (!audioSm_isStreamingFailedSpecialTag()) {
            playMessage_errorPlayingAudio(); // Generic error if no specific streaming error for special tags
        }
        // The rfidAvailableCb will handle scene/display changes based on audioSm_streamingFailedSpecialTag
    } else {
        ESP_LOGI(TAG, "Playback successful for RFID: %" PRIu64 ", Chapter: %u. Staying in AUDIO_PLAYER.", rfid, audioSm_getChapterPlaying());
        // Logging was already done in the success branches.
        // Scene and display should remain as set earlier (AUDIO_PLAYER).
    }
}
void audioManager_init(void)
{
    esp_log_level_set(TAG, ESP_LOG_DEBUG);
    ESP_LOGI(TAG, "Audio init started");

#if PRJ_CONFIG_DEV_TEST == 1
    ESP_LOGI(TAG, "SD card init success");
#endif

    if (ESP_OK != createQueues())
    {
        ESP_LOGE(TAG, "Error in audio queues init, stopping audio init");
        systemSm_setSysError(E_SYS_ERR_AUDIO_INIT_FAILED);
        LOG_STATUS_JSON("audioHardware", false);
        return;
    }
    LOG_STATUS_JSON("audioHardware", true);
    xTaskCreatePinnedToCore(
        audioTask,                                                  /* Function to implement the task */
        "audio-app",                                                /* Name of the task */
        16384,                                                      /* Stack size in words */
        NULL,                                                       /* Task input parameter */
        PRJ_CONFIG_AUDIO_MANAGER_TASK_PRIORITY | portPRIVILEGE_BIT, /* Priority of the task */
        NULL,                                                       /* Task handle. */
        0                                                           /* Core where the task should run */
    );
    // play startup message only when waking up from sleep
    esp_reset_reason_t reason = esp_reset_reason();
    if (reason != ESP_RST_DEEPSLEEP)
    {
        playMessage_startup();
    }
    else
    {
        playMessage_wakeupFromSleep();
    }

    audioDownloader_init();

    ESP_LOGI(TAG, "Audio task initialised and started");
}

void audio_errorcase(void)
{
    ESP_LOGE(TAG, "Error condition in audio playback");
    logger_putStringLog("Error in playing audio from CMS");
    audioSm_setError(true);
    // rfidSm_tagAvailable(false);
    // rfidSm_setCurrentTag(0);
}

void audio_info(const char *info)
{
    ESP_LOGD(TAG, "[audio debug] %s", info);
}

void audio_log(uint8_t logLevel, const char *msg, const char *arg)
{
    switch (logLevel)
    {
    case 1:
        ESP_LOGE(TAG, "%s%s", msg, arg);
        break;
    case 2:
        ESP_LOGW(TAG, "%s%s", msg, arg);
        break;
    case 3:
        ESP_LOGI(TAG, "%s%s", msg, arg);
        break;
    case 4:
        ESP_LOGD(TAG, "%s%s", msg, arg);
        break;
    default:
        break;
    }
}

void audio_eof_stream(const char *)
{
    ESP_LOGI(TAG, "End of file playing");
    audioSm_setPlaying(false);
    if (audioSm_isPlayingTrack())
    {
        ESP_LOGI(TAG, "Playing next track");
        audioSm_setPlayingTrack(false);
        audioSm_chapterInc();
        audioSm_setPlayNext(true);
    }
}

void audio_eof_mp3(const char *)
{
    ESP_LOGI(TAG, "End of file playing");
    audioSm_setPlaying(false);
    if (audioSm_isPlayingTrack())
    {
        ESP_LOGI(TAG, "Playing next track");
        audioSm_setPlayingTrack(false);
        audioSm_chapterInc();
        audioSm_setPlayNext(true);
    }
}

void audio_eof_speech(const char *)
{
    ESP_LOGD(TAG, "End of TTS");
    audioSm_setPlaying(false);
}

static void batteryLowAlert(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    audioManager_stopSong();
    playMessage_lowBattery();
}

static void wifiStateCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    if (systemSm_getScene() != E_SCENE_ID_SETUP)
    {
        if (E_WIFI_STATE_CONNECTING == wifiSm_getState())
        {
            playMessage_connect();
            wifiConnectOnce = false;
        }
        else if (E_WIFI_STATE_CONNECTED == wifiSm_getState())
        {
            if (wifiConnectOnce == false)
            {
                playMessage_connected();
                wifiConnectOnce = true;
            }
        }
        else if (E_WIFI_STATE_DISCONNECTED == wifiSm_getState())
        {
            playMessage_disconnected();
        }
    }
}

void am_debounceTimerCallback(TimerHandle_t xTimer)
{
    if (!audioSm_isPlaying())
    {
        playMessage_volumeChanged();
    }
}

static void am_setupDebounceTimer(uint16_t ms)
{
    if (debounceTimer == NULL)
    {
        // Create a one-shot timer
        debounceTimer = xTimerCreate("debounceTimer", pdMS_TO_TICKS(ms), pdFALSE, (void *)0, am_debounceTimerCallback);
        if (debounceTimer == NULL)
        {
            // Handle timer creation failure
            ESP_LOGE(TAG, "Failed to create debounce timer");
            return;
        }

        // Start the timer
        if (xTimerStart(debounceTimer, 0) != pdPASS)
        {
            ESP_LOGE(TAG, "Failed to start debounce timer");
            xTimerDelete(debounceTimer, 0);
            debounceTimer = NULL;
        }
    }
    else
    {
        // If the timer is already running, reset it with the new timeout
        if (xTimerReset(debounceTimer, pdMS_TO_TICKS(ms)) != pdPASS)
        {
            ESP_LOGE(TAG, "Failed to reset debounce timer");
        }
    }
}

static void volumeChangedCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    audioManager_setVolume(audioSm_getVolume());
    if (!audioSm_isPlaying())
    {
        am_setupDebounceTimer(800);
    }
    ESP_LOGI(TAG, "VOLUME: %d", audioSm_getVolume());
}

static void leftButtonCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    // Check if the system is in the Audio Player scene and the left button had a single click
    if (E_SCENE_ID_AUDIO_PLAYER == systemSm_getScene())
    {
        if (BUTTON_CLICK_SINGLE == buttonSm_getLeftButtonClick())
        {
            // The user has confirmed the selected chapter via a single left click
            audioManager_stopSong();
            // Optional: Update display to show confirmation (e.g., back to play frame)
            // displayManager_displayFrame(E_DISP_FRAME_AUDIO_PLAYER); // Assuming this is the main playback frame

            // Ensure any ongoing HTTP client connection from a previous stream attempt is cleaned up
            if (_httpClient != NULL)
            {
                esp_http_client_cleanup(_httpClient);
                _httpClient = NULL;
            }

            // Set the audio state machine's "playing" chapter number to the user's selected chapter
            audioSm_setPlayingChapterNum(audioSm_getChapterSelected());
            ESP_LOGI(TAG, "Left button confirms chapter selection: Playing chapter %u", audioSm_getChapterSelected());

            // --- CRITICAL FIX: Ensure audioSm_isPaused is false if we want to play ---
            // If the audio was paused when chapter changed, audioSm_isPaused would be true.
            // We want the new chapter to start playing, so clear the paused state.
            if (audioSm_isPaused() && paused) {
                ESP_LOGI(TAG, "Chapter changed while paused. Forcing unpause for new playback.");
                audioSm_togglePause(); // This sets audioSm_isPaused to false.
            }
            // --- END CRITICAL FIX ---

            // Start playback of the selected chapter.
            // audioManager_playChapter handles stopping current audio and starting the new one (local file or stream).
            // It will also set audioSm_setPlaying(true) via audioTask.
            audioManager_playChapter(audioSm_getChapterSelected());

            // --- ADDITIONAL FIX: Explicitly "resume" if playChapter didn't start audio ---
            // The problem indicates audio->connecttohost/connecttoFS might not always start playback
            // if it was previously paused. The audio->pauseResume() function *does* start it.
            // So, if after calling playChapter, audioSm_isPlayingTrack() is true (meaning it should be playing)
            // but we need to ensure audio actually starts playing, we can send a "resume" command.
            if (audioSm_isPlayingTrack() && !audioSm_isPaused() && paused) {
                // If it's supposed to be playing and not paused, but not audible,
                // sending a resume command effectively kick-starts it.
                ESP_LOGI(TAG, "Attempting explicit audioManager_pauseResume(false) to ensure playback starts.");
                paused =!paused;
                audioManager_pauseResume(false); // Send a resume command.
            }
            // --- END ADDITIONAL FIX ---

            // After handling the button click event, clear the button state and deregister this specific handler
            // until it's needed again (e.g., when chapter selection UI is active).
            sm_notificationDeregister(SM_NOTIFICATION_LEFT_BUTTON_CLICK, leftButtonCb);
            buttonSm_clearLeftButtonClick(); // Clear the single click event for this button
        }
    }
}
static void rightButtonCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    if (E_SCENE_ID_AUDIO_PLAYER == systemSm_getScene())
    {
        if (BUTTON_CLICK_SINGLE == buttonSm_getRightButtonClick())
        {
            paused = !paused;
            audioSm_togglePause();
            buttonSm_clearRightButtonClick();
        }
    }
}

static void playNextCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    if (E_SCENE_ID_AUDIO_PLAYER == systemSm_getScene())
    {
        if (audioSm_toPlayNext())
        {
            audioSm_setPlayingChapterNum(audioSm_getChapterSelected());
            audioManager_playChapter(audioSm_getChapterSelected());
            audioSm_setPlayNext(false);
        }
    }
}

static void chapterChangedCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    if (E_SCENE_ID_AUDIO_PLAYER == systemSm_getScene() && audioSm_isPlayingTrack())
    {
        buttonSm_clearLeftButtonClick();
        sm_notificationDeregister(SM_NOTIFICATION_LEFT_BUTTON_CLICK, leftButtonCb);
        sm_notificationRegister(SM_NOTIFICATION_LEFT_BUTTON_CLICK, leftButtonCb);
    }
}

static void pauseResumeCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    if (E_SCENE_ID_AUDIO_PLAYER == systemSm_getScene() && audioSm_isPlayingTrack())
    {
        audioManager_pauseResume(audioSm_isPaused());
        if (audioSm_isPaused())
        {
            logger_putRfid(rfidSm_getCurrentTag(), PRJ_CONFIG_PAUSE_PLAYBACK_CHAP_VALUE);
        }
        else
        {
            logger_putRfid(rfidSm_getCurrentTag(), audioSm_getChapterPlaying());
        }
    }
}

static void rfidAvailableCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    uint64_t current_detected_rfid = rfidSm_getCurrentTag(); // Get the tag ID at the start of the event

    if (rfidSm_isTagAvailable() && current_detected_rfid != 0)
    {
        // This block runs when a new tag is detected.
        ESP_LOGI(TAG, "RFID tag available detected, RFID: %" PRIu64, current_detected_rfid);

        // --- Step 1: Stop any currently playing audio and clean up previous state ---
        // This is crucial when switching tags or starting a new tag's audio.
        audioManager_stopSong();
        if (_httpClient != NULL)
        {
            esp_http_client_cleanup(_httpClient);
            _httpClient = NULL;
        }

        // Reset relevant audioSm state flags to a clean starting point for the new tag
        audioSm_setPlayingTrack(false); // Assume not playing track until playback starts successfully
        audioSm_setPaused(false);       // Not paused when starting a new tag
        // audioSm_setPlaying(false);   // Let playChapter set this when audio starts
        audioSm_setPlayNext(false);     // No pending 'play next' from previous tag
        audioSm_setError(false);        // Clear any previous error state
        // Reset the special failure flag at the start of a new tag event sequence
        audioSm_setStreamingFailedSpecialTag(false);
       
        // Clear button states for a fresh interaction context with the new tag
        buttonSm_clearRightButtonClick();
        buttonSm_clearLeftButtonClick();

        // Store the new RFID as the last active one *before* processing it
        audioSm_setLastRfid(current_detected_rfid);
        ESP_LOGD(TAG, "Set audioSm_setLastRfid to %" PRIu64, current_detected_rfid);

        // --- Step 2: Process the new tag and attempt playback ---

        // Read context for non-special tags. This will set initial selected chapter and seek.
        if (current_detected_rfid != PRJ_CONFIG_RADIO_TAG_ID && current_detected_rfid != PRJ_CONFIG_SLEEP_SOUND_TAG)
        {
            am_readContext(current_detected_rfid); // Reads last chapter/seek from ctx.json
            // If am_readContext didn't find context or resume is false, chapter will be 1 and seek 0.
        }
        else if(current_detected_rfid == PRJ_CONFIG_SLEEP_SOUND_TAG)
        {
            // For special tags (Radio/Sleep Sound), always start from chapter 1 unless resuming
            // If context was read for a special tag (e.g., saved radio channel), am_readContext handles resume.
            // If not resuming (e.g., fresh scan or context missing), ensure chapter is 1.
                 audioSm_resetChapter();
                 audioSm_setMaxChapters(PRJ_CONFIG_SLEEP_MAX_CHANNELS);
        }
        else
        {
            audioSm_resetChapter();
            audioSm_setMaxChapters(PRJ_CONFIG_RADIO_MAX_CHANNELS); 
        }
         ESP_LOGI(TAG, "Initial state for RFID %" PRIu64 ": Selected Chapter=%u, Seek=%ld",
                  current_detected_rfid, audioSm_getChapterSelected(), audioSm_getSeek());


        // Register audio player buttons - these handlers are needed if we transition to AUDIO_PLAYER scene
        // Register them now, they will be active once the scene is set.
        sm_notificationRegister(SM_NOTIFICATION_RIGHT_BUTTON_CLICK, rightButtonCb);
        sm_notificationRegister(SM_NOTIFICATION_PLAY_NEXT, playNextCb);
        sm_notificationRegister(SM_NOTIFICATION_PAUSE_RESUME, pauseResumeCb);
        sm_notificationRegister(SM_NOTIFICATION_CHAPTER, chapterChangedCb);
        sm_notificationRegister(SM_NOTIFICATION_LEFT_BUTTON_CLICK, leftButtonCb); // Register chapter select handler

        // Play entry chime/message based on tag type *before* attempting playback
        if (current_detected_rfid == PRJ_CONFIG_RADIO_TAG_ID || current_detected_rfid == PRJ_CONFIG_SLEEP_SOUND_TAG)
        {
            // Play appropriate chime for special tags
             // playMessage_sleepRadioSoundEntryChime(); // Implement this message if needed
        }
        else
        {
            playMessage_rfidInserted(); // Plays /intr/sys/07.mp3 or similar
        }

        // --- Set Scene and Attempt Playback ---
        // Attempt to set scene to AUDIO_PLAYER immediately upon detecting a valid tag.
        systemSm_setScene(E_SCENE_ID_AUDIO_PLAYER);
        // Update display to indicate state change attempt
        // displayManager_displayFrame(E_DISP_FRAME_AUDIO_PLAYER); // Assuming Frame 2 is AUDIO_PLAYER

        // Set the chapter number that we are about to attempt playing
        audioSm_setPlayingChapterNum(audioSm_getChapterSelected());
        ESP_LOGI(TAG, "Attempting playback for RFID: %" PRIu64 ", Chapter: %u", current_detected_rfid, audioSm_getChapterSelected());

        // Attempt to play - this function handles playing audio/stream and signals streaming failure for special tags internally.
        // It also sets audioSm_setPlayingTrack(true) on success and logs using logger_putRfid.
        // On failure, it stops audio, logs failure, and might play an error sound.
        bool playbackAttempted = true; // Assume we attempted playback if we reach this point
        audioManager_playChapter(audioSm_getChapterSelected());

        // --- Step 3: Handle Playback Outcome (within this same 'if' block) ---
        // After the call to playChapter, check the state to decide the final scene/display logic if playback failed.

        // The audioManager_playChapter function is expected to handle logging (logger_putRfid)
        // and playing specific error messages (e.g., internet not connected, error playing audio) internally.
        // It also sets audioSm_isPlayingTrack() on success and audioSm_streamingFailedSpecialTag() on special tag streaming failure.

        // Check if playback *did not* start successfully for any reason
        if (!audioSm_isPlayingTrack()) {
             ESP_LOGE(TAG, "Playback failed for RFID: %" PRIu64 ", Chapter: %u. Transitioning to IDLE.", current_detected_rfid, audioSm_getChapterSelected());

             // --- Perform Comprehensive Cleanup for Playback Failure ---
             // Ensure audio is stopped (redundant if handled in playChapter, but safe)
             audioManager_stopSong();
             if (_httpClient != NULL) { esp_http_client_cleanup(_httpClient); _httpClient = NULL; }

             // Reset state flags to a clean IDLE-like state
             audioSm_setPlayingTrack(false); audioSm_setPaused(false); audioSm_setPlaying(false); audioSm_setPlayNext(false);
             audioSm_setError(false); // Clear any error
             audioSm_setStreamingFailedSpecialTag(false); // Clear this flag regardless of type of failure

             // Reset chapter/seek etc. associated with the failed tag
             audioSm_resetChapter();
             audioSm_resetMaxChapters();
             audioSm_setResume(false);
             audioSm_resetSeek();
             // Keep audioSm_getLastRfid() until the system fully leaves the context of this tag, or clear if desired.

             // *** Reset RFID MANAGER STATE if failure means the tag is effectively 'removed' from the system's perspective ***
             rfidSm_tagAvailable(false); // Explicitly set tag as not available
             rfidSm_setCurrentTag(0);   // Clear the current tag ID
             // **************************************************
             audioSm_resetLastRfid(); // Safe to clear last RFID after handling the failure

             // --- Transition Scene, Display, and Button Handlers to IDLE ---
             systemSm_setScene(E_SCENE_ID_IDLE);

             // Deregister ALL audio player specific notification handlers
             sm_notificationDeregister(SM_NOTIFICATION_RIGHT_BUTTON_CLICK, rightButtonCb);
             sm_notificationDeregister(SM_NOTIFICATION_PLAY_NEXT, playNextCb);
             sm_notificationDeregister(SM_NOTIFICATION_PAUSE_RESUME, pauseResumeCb);
             sm_notificationDeregister(SM_NOTIFICATION_CHAPTER, chapterChangedCb);
             sm_notificationDeregister(SM_NOTIFICATION_LEFT_BUTTON_CLICK, leftButtonCb);

             // Error sound should have been played by audioManager_playChapter's failure path.
             // Logger handled in playChapter's failure path.
             // Ensure display is set to IDLE frame
             // displayManager_displayFrame(E_DISP_FRAME_IDLE); // Explicitly send Frame 0

        } else {
             // Playback started successfully. The scene is already AUDIO_PLAYER.
             ESP_LOGI(TAG, "Playback successful for RFID: %" PRIu64 ", Chapter: %u. Staying in AUDIO_PLAYER.", current_detected_rfid, audioSm_getChapterPlaying());
             // logger_putRfid was handled inside audioManager_playChapter for success case.
             // Scene and display should remain as set earlier (AUDIO_PLAYER).
        }

    }
    else // rfidSm_isTagAvailable() is false or current_detected_rfid is 0
    {
        // This block runs when no tag is currently available.
        // We should only transition to IDLE if we were previously in a state associated with a tag.
        // Check if the system is currently in the AUDIO_PLAYER scene OR if audioSm_getLastRfid() indicates a tag was recently active.
        if (systemSm_getScene() == E_SCENE_ID_AUDIO_PLAYER || audioSm_getLastRfid() != 0)
        {
             ESP_LOGI(TAG, "No RFID tag available signal received and system was in an active state. Transitioning to IDLE.");

            uint64_t last_active_rfid = audioSm_getLastRfid();
             if (last_active_rfid != 0 && last_active_rfid != PRJ_CONFIG_RADIO_TAG_ID && last_active_rfid != PRJ_CONFIG_SLEEP_SOUND_TAG)
             {
                 playMessage_rfidRemoved(); // Plays /intr/sys/10.mp3 or similar
                 am_saveContext();
             }
             else if (last_active_rfid != 0) // Was a special tag (Radio/Sleep Sound)
             {
                 playMessage_sleepRadioSoundExitChime(); // Play appropriate chime for special tag removal
             }

             // --- Perform Comprehensive Cleanup and State Reset for Tag Removal ---
             audioManager_stopSong();
             if (_httpClient != NULL) { esp_http_client_cleanup(_httpClient); _httpClient = NULL; }

             // Reset all audioSm state flags to a clean IDLE state
             audioSm_setPlayingTrack(false); audioSm_setPaused(false); audioSm_setPlaying(false); audioSm_setPlayNext(false);
             audioSm_setError(false); // Clear any error flag
             audioSm_setStreamingFailedSpecialTag(false); // Clear this too on full removal

             // Reset chapter/seek etc.
             audioSm_resetChapter();
             audioSm_resetMaxChapters();
             audioSm_setResume(false);
             audioSm_resetSeek();

             // Clear button states (clear ui-man's button states)
             buttonSm_clearRightButtonClick();
             buttonSm_clearLeftButtonClick();

             // Play exit chime/message - Use audioSm_getLastRfid() here BEFORE resetting it

             audioSm_resetLastRfid(); // Now safe to reset last RFID

             // *** Ensure RFID MANAGER STATE IS RESET if the underlying driver doesn't handle it automatically on tag loss ***
             // rfidSm_tagAvailable(false); // The 'else' block implies this, but explicit is safe.
             // rfidSm_setCurrentTag(0);   // The 'else' block implies this, but explicit is safe.
             // **************************************************

             // --- Transition Scene, Display, and Button Handlers to IDLE ---
             systemSm_setScene(E_SCENE_ID_IDLE);

             // Deregister ALL audio player specific notification handlers
             sm_notificationDeregister(SM_NOTIFICATION_RIGHT_BUTTON_CLICK, rightButtonCb);
             sm_notificationDeregister(SM_NOTIFICATION_CHAPTER, chapterChangedCb);
             sm_notificationDeregister(SM_NOTIFICATION_LEFT_BUTTON_CLICK, leftButtonCb);
             sm_notificationDeregister(SM_NOTIFICATION_PAUSE_RESUME, pauseResumeCb);
             sm_notificationDeregister(SM_NOTIFICATION_PLAY_NEXT, playNextCb);

             logger_putRfid(0, 0); // Log state 0,0 when transitioning to a true IDLE state (no tag)

             // Ensure display is set to IDLE frame
             // displayManager_displayFrame(E_DISP_FRAME_IDLE); // Explicitly send Frame 0

        } else {
            // If this callback is triggered but rfidSm_isTagAvailable() is false and we were NOT in an active tag state,
            // it means we are likely already in IDLE. Log a debug message and do nothing to avoid spam.
            ESP_LOGD(TAG, "rfidAvailableCb triggered, but no tag available and system already in or transitioning to IDLE. No action needed.");
        }
    }
}