/**
 * @file        logger.c
 * @ingroup     components
 * @brief       Robust Online logging component, direct-to-SD, 3x retry per endpoint, only clear log after both succeed.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 */

 #include "logger.h"
 #include "freertos/FreeRTOS.h"
 #include "freertos/queue.h"
 #include "esp_log.h"
 #include "model.h"
 #include "cJSON.h"
 #include "sm_notification.h"
 #include <NetworkClientSecure.h>
 #include "esp_http_client.h"
 #include "esp_crt_bundle.h"
 #include <time.h>
 #include <SD_MMC.h>
 #include "sd_card.h"
 #include "mqtt_manager.h"
 
 #define LOG_STORE_PATH "/log/tosend.txt"
 #define LOG_SENT_PATH  "/log/sent.txt"
 #define LOGGER_QUEUE_SIZE 16       // Small queue is now OK - logs go to SD instantly
 #define LOGGER_DELAY_MS 3000
 #define LOGGER_SEND_STEPS 1
 #define LOGGER_SEND_MS (LOGGER_DELAY_MS * LOGGER_SEND_STEPS)
 #define LOGGER_MIN_HEAP 60000 // Minimum heap needed to try POST
 
 typedef struct {
     tLoggerDataType type;
     uint64_t ts;
     uint16_t dataLen;
     uint8_t data[256];
 } tLogData;
 
 typedef struct {
     int atom_retry;
     int zippy_retry;
     bool atom_ok;
     bool zippy_ok;
     bool initialized;
 } log_post_state_t;
 
 #define LOGGER_MAX_RETRIES 3
 
 static QueueHandle_t logQueue;
 static const char *TAG = "logger";
 static log_post_state_t post_state = {0};
 
 static bool is_time_set(void) {
     time_t now; struct tm timeinfo;
     time(&now); localtime_r(&now, &timeinfo);
     return (timeinfo.tm_year >= (2016 - 1900));
 }
 
 static unsigned long long getEpochTimeNum(void) {
     time_t now; struct tm timeinfo;
     if (!getLocalTime(&timeinfo)) return 0;
     time(&now);
     return now * 1000LLU;
 }
 
 static void setClock(void) {
     setenv("TZ", "IST-5:30", 1); tzset();
     configTime(0, 0, "in.pool.ntp.org");
     ESP_LOGD(TAG, "Waiting for NTP time sync..");
     time_t nowSecs = time(NULL);
     while (nowSecs < 8 * 3600 * 2) {
         vTaskDelay(pdMS_TO_TICKS(500));
         yield();
         nowSecs = time(NULL);
     }
     struct tm timeinfo;
     gmtime_r(&nowSecs, &timeinfo);
     ESP_LOGD(TAG, "Current time: %s", asctime(&timeinfo));
 }
 
 static void wifiStateCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data) {
     if (E_WIFI_STATE_CONNECTED == wifiSm_getState()) {
         ESP_LOGI(TAG, "Connected to WiFi");
         if (!is_time_set()) {
             ESP_LOGI(TAG, "Getting time from NTP");
             setClock();
         }
         struct tm timeinfo;
         time_t nowSecs = time(NULL);
         gmtime_r(&nowSecs, &timeinfo);
         ESP_LOGI(TAG, "Current time: %s", asctime(&timeinfo));
     } else if (E_WIFI_STATE_DISCONNECTED == wifiSm_getState()) {
         ESP_LOGI(TAG, "Disconnected from WiFi");
     }
 }
 
 static void logger_putData(tLogData data) {
     if (!logQueue) { ESP_LOGE(TAG, "Log queue not created"); return; }
     data.ts = getEpochTimeNum();
     if (xQueueSendToBack(logQueue, &data, pdMS_TO_TICKS(10)) == errQUEUE_FULL) {
         tLogData dummyBuffer = {E_LOGGER_DATA_NONE, 0, 0, {0}};
         if (xQueueReceive(logQueue, &dummyBuffer, pdMS_TO_TICKS(10)) == pdPASS) {
             if (xQueueSendToBack(logQueue, &data, pdMS_TO_TICKS(10)) != pdPASS) {
                 ESP_LOGE(TAG, "Error in putting data on the queue");
             }
         } else {
             ESP_LOGE(TAG, "Error in putting data on log queue: full and cannot dequeue");
         }
     }
 }

const char* task_state_to_str(eTaskState state) 
{
    switch (state) {
        case eRunning:   return "Running";
        case eReady:     return "Ready";
        case eBlocked:   return "Blocked";
        case eSuspended: return "Suspended";
        case eDeleted:   return "Deleted";
        default:         return "Invalid";
    }
}

char *generate_task_status_json(void)
{
    const int max_tasks = 25;
    TaskStatus_t task_status_array[max_tasks];
    UBaseType_t num_tasks;
    cJSON *root = cJSON_CreateObject();
    cJSON *tasks = cJSON_CreateArray();

    num_tasks = uxTaskGetSystemState(task_status_array, max_tasks, NULL);
    ESP_LOGI("Task-Monitor", "Captured %u tasks", num_tasks);

    for (int i = 0; i < num_tasks; i++) {
        TaskStatus_t *ts = &task_status_array[i];
        cJSON *task_obj = cJSON_CreateObject();

        cJSON_AddStringToObject(task_obj, "name", ts->pcTaskName);
        cJSON_AddNumberToObject(task_obj, "stack_free_words", ts->usStackHighWaterMark);
        cJSON_AddNumberToObject(task_obj, "priority", ts->uxCurrentPriority);
        cJSON_AddStringToObject(task_obj, "state", task_state_to_str(ts->eCurrentState));

        cJSON_AddItemToArray(tasks, task_obj);
    }

    cJSON_AddItemToObject(root, "tasks", tasks);
    cJSON_AddNumberToObject(root, "heap_free", esp_get_free_heap_size());
    cJSON_AddNumberToObject(root, "heap_min_free", esp_get_minimum_free_heap_size());

    // Create JSON string
    char *msg = cJSON_Print(root);

    // Cleanup JSON object (not the string!)
    cJSON_Delete(root);

    return msg;
}

 static cJSON *create_json_object(void) {
     cJSON *root = cJSON_CreateObject();
     char deviceIdStr[PRJ_CONFIG_DEVICE_ID_LEN] = {0};
     systemSm_getDeviceId(deviceIdStr);
     char versionStr[PRJ_CONFIG_SW_VER_LEN] = {0};
     versionSm_getVersionString(versionStr);
     cJSON_AddStringToObject(root, "uid", deviceIdStr);
     cJSON_AddStringToObject(root, "firmwareVersion", versionStr);
     if (batterySm_getBatteryCharge() > 0 && batterySm_getBatteryChargeMv() > 0) {
         cJSON_AddNumberToObject(root, "batteryPercentage", batterySm_getBatteryCharge());
         cJSON_AddNumberToObject(root, "batteryVoltage", batterySm_getBatteryChargeMv());
     }
     if (wifiSm_getState() == E_WIFI_STATE_CONNECTED) {
         cJSON_AddBoolToObject(root, "wifiConnected", true);
     } else if (wifiSm_getState() == E_WIFI_STATE_CONNECTING) {
         cJSON_AddBoolToObject(root, "wifiSetupMode", true);
     } else {
         cJSON_AddBoolToObject(root, "wifiConnected", false);
     }
     cJSON_AddNumberToObject(root, "volume", audioSm_getVolume());
     cJSON_AddBoolToObject(root, "charging", batterySm_isCharging());
     cJSON_AddBoolToObject(root, "fotaStatus", otaSm_isRunning());

     char *task_json_str = generate_task_status_json();
     if (task_json_str) {
         cJSON *task_obj = cJSON_Parse(task_json_str);
         free(task_json_str);
         if (task_obj) {
             cJSON_AddItemToObject(root, "tasks_states", task_obj);
         } else {
             ESP_LOGW("JSON", "Failed to parse task status JSON");
         }
     }
     return root;
 }
 
 static void logger_storeObject(tLogData dataPoint) {
     cJSON *root = create_json_object();
     cJSON_AddNumberToObject(root, "ts", dataPoint.ts);
     switch (dataPoint.type) {
     case E_LOGGER_DATA_STRING_LOG:
         cJSON_AddStringToObject(root, "log", (char *)dataPoint.data);
         break;
     case E_LOGGER_DATA_RIGHT_BUTTON_PRESS:
     case E_LOGGER_DATA_LEFT_BUTTON_PRESS: {
         char string[8] = {0};
         switch ((button_click_e)dataPoint.data[0]) {
         case BUTTON_CLICK_SINGLE: memcpy(string, "short", 5); break;
         case BUTTON_CLICK_MEDIUM: memcpy(string, "medium", 6); break;
         case BUTTON_CLICK_LONG:   memcpy(string, "long", 4); break;
         case BUTTON_CLICK_DOUBLE: memcpy(string, "double", 6); break;
         default: break;
         }
         if (dataPoint.type == E_LOGGER_DATA_RIGHT_BUTTON_PRESS)
             cJSON_AddStringToObject(root, "rightButtonPress", string);
         else
             cJSON_AddStringToObject(root, "leftButtonPress", string);
         break;
     }
     case E_LOGGER_DATA_LEFT_KNOB_POS:
     case E_LOGGER_DATA_RIGHT_KNOB_POS: {
         int32_t value = 0;
         value |= dataPoint.data[0];
         value |= (dataPoint.data[1] << 8);
         value |= (dataPoint.data[2] << 16);
         value |= (dataPoint.data[3] << 24);
         if (dataPoint.type == E_LOGGER_DATA_LEFT_KNOB_POS)
             cJSON_AddNumberToObject(root, "leftKnobPosition", value);
         else
             cJSON_AddNumberToObject(root, "rightKnobPosition", value);
         break;
     }
     case E_LOGGER_DATA_RFID_TAG: {
         uint64_t value = 0;
         memcpy(&value, dataPoint.data, sizeof(uint64_t));
         cJSON_AddNumberToObject(root, "rfid", value);
         cJSON_AddNumberToObject(root, "songNumber", (value == 0) ? 0 : dataPoint.data[8]);
         break;
     }
     case E_LOGGER_DATA_SONG_NUMBER:
         cJSON_AddNumberToObject(root, "rfid", rfidSm_getCurrentTag());
         cJSON_AddNumberToObject(root, "songNumber", dataPoint.data[0]);
         break;
     case E_LOGGER_MCU_CRASH:
         cJSON_AddBoolToObject(root, "mcuCrash", (bool)dataPoint.data[0]);
         break;
     case E_LOGGER_WAKEUP:
         cJSON_AddBoolToObject(root, "wakeup", (bool)dataPoint.data[0]);
         break;
     case E_LOGGER_SLEEP:
         cJSON_AddBoolToObject(root, "sleep", true);
         break;
     case E_LOGGER_DOWNLOAD_TRACK_DATA: {
         ESP_LOGI(TAG, "Sending rfid download data to SD card");
         uint64_t rfid = 0;
         memcpy(&rfid, dataPoint.data, sizeof(uint64_t));
         cJSON_AddNumberToObject(root, "rfidDownloadComplete", rfid);
         cJSON_AddNumberToObject(root, "chapterDownloadComplete", dataPoint.data[8]);
         break;
     }
     case E_LOGGER_DATA_PERIODIC:
         cJSON_AddBoolToObject(root, "sleep", false);
         break;
     default: break;
     }
     if (!SD_MMC.exists("/log")) SD_MMC.mkdir("/log");
 
     if (!SD_MMC.exists(LOG_STORE_PATH)) {
         File file = SD_MMC.open(LOG_STORE_PATH, FILE_APPEND, true);
         if (!file) {
             ESP_LOGE(TAG, "Cannot open file to write");
             cJSON_Delete(root);
             return;
         }
         file.print("[");
         file.close();
     } else {
         File file = SD_MMC.open(LOG_STORE_PATH, FILE_APPEND);
         if (file) {
             file.print(",");
             file.close();
         } else {
             ESP_LOGE(TAG, "Error appending comma to log file");
         }
     }
     char *jsonString = cJSON_PrintUnformatted(root);

     /************************Send the metric to the mqtt server*************************/
     
    //  int local_id = esp_mqtt_client_publish(client, mqtt_topics[TOPIC_DEVICE_STATUS], jsonString, 0, 0, 0);
    //  ESP_LOGI(TAG, "Sent the device metrics to the MQTT server, publish message id : %d", local_id);

     /***********************************************************************************/
     
     File file = SD_MMC.open(LOG_STORE_PATH, FILE_APPEND);
     if (file) {
         file.print(jsonString);
         file.close();
         ESP_LOGD(TAG, "Data point JSON file written successfully!");
     } else {
         ESP_LOGE(TAG, "Error opening file for writing");
     }
     cJSON_Delete(root);
     free(jsonString);
 }
 
 static bool logger_parseResponse(char *data, size_t data_len) {
     if (!data || data_len == 0) return false;
     cJSON *json = cJSON_ParseWithLength(data, data_len);
     cJSON *success = cJSON_GetObjectItemCaseSensitive(json, "success");
     bool ret = (cJSON_IsBool(success) && success->valueint == 1);
     if (ret) {
         cJSON *ota_url = cJSON_GetObjectItemCaseSensitive(json, "fota_url");
         if (ota_url && cJSON_IsString(ota_url) && ota_url->valuestring && ota_url->valuestring[0] != '\0') {
             ESP_LOGI(TAG, "OTA found to do: %s", ota_url->valuestring);
             otaSm_setAvailable(true);
             otaSm_setUrl(ota_url->valuestring, strlen(ota_url->valuestring));
         } else {
             ESP_LOGD(TAG, "OTA not available or empty");
         }
     } else {
         ESP_LOGE(TAG, "Failure received from device hub or bad value for 'success'");
     }
     cJSON_Delete(json);
     return ret;
 }
 
 esp_err_t _http_event_handler(esp_http_client_event_t *evt) {
     switch (evt->event_id) {
     case HTTP_EVENT_ERROR:      ESP_LOGD(TAG, "HTTP_EVENT_ERROR"); break;
     case HTTP_EVENT_ON_CONNECTED: ESP_LOGD(TAG, "HTTP_EVENT_ON_CONNECTED"); break;
     case HTTP_EVENT_HEADER_SENT: ESP_LOGD(TAG, "HTTP_EVENT_HEADER_SENT"); break;
     case HTTP_EVENT_ON_HEADER:  ESP_LOGD(TAG, "HTTP_EVENT_ON_HEADER, key=%s, value=%s", evt->header_key, evt->header_value); break;
     case HTTP_EVENT_ON_DATA:
         ESP_LOGD(TAG, "HTTP_EVENT_ON_DATA, len=%d", evt->data_len);
         if (evt->data_len > 0)
             logger_parseResponse((char *)evt->data, evt->data_len);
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
 
 static void logger_sendObject(void) {
     if (systemSm_getScene() == E_SCENE_ID_SETUP ||
         wifiSm_getState() != E_WIFI_STATE_CONNECTED ||
         esp_get_free_heap_size() < LOGGER_MIN_HEAP) {
         ESP_LOGW(TAG, "Skipping POST: AP mode, WiFi down or low heap (%lu)", esp_get_free_heap_size());
         return;
     }
     char _url[1024] = {0};
     char _data[4096] = {0};
     static char post_sd_sha[33] = {0};
     if (!SD_MMC.exists(LOG_STORE_PATH)) return;
 
     File file = SD_MMC.open(LOG_STORE_PATH, FILE_APPEND);
     if (!file) { ESP_LOGE(TAG, "Cannot open file to send"); return; }
     file.print("]");
     file.close();
 
     file = SD_MMC.open(LOG_STORE_PATH, FILE_READ);
     if (!file) { ESP_LOGE(TAG, "Cannot open file to read"); return; }
     uint16_t pos = 0;
     ESP_LOGD(TAG, "Size of file %d", file.size());
     while (file.available() && pos < sizeof(_data) - 1) {
         _data[pos++] = file.read();
     }
     _data[pos] = '\0';
     file.close();
     ESP_LOGD(TAG, "Data to be sent: %s", _data);
 
     if (!post_state.initialized) {
         post_state.atom_retry = 0;
         post_state.zippy_retry = 0;
         post_state.atom_ok = false;
         post_state.zippy_ok = false;
         post_state.initialized = true;
     }
 
     if (!post_state.atom_ok && post_state.atom_retry < LOGGER_MAX_RETRIES) {
         memset(_url, 0, sizeof(_url));
         strcat(_url, PRJ_CONFIG_ATOM_IOT_URL);
         strcat(_url, PRJ_CONFIG_ATOM_IOT_POST_API); strcat(_url, "?app_id="); strcat(_url, PRJ_CONFIG_ATOM_IOT_APP_ID);
         strcat(_url, "&model_id="); strcat(_url, PRJ_CONFIG_ATOM_IOT_MODEL_ID);
         strcat(_url, "&apikey="); strcat(_url, PRJ_CONFIG_ATOM_IOT_API_KEY);
 
         ESP_LOGD(TAG, "Sending data to AtomIoT URL: %s", _url);
 
         esp_http_client_config_t config1 = {
             .url = _url, .method = HTTP_METHOD_POST, .event_handler = _http_event_handler,
             .transport_type = HTTP_TRANSPORT_OVER_SSL,
             .buffer_size = sizeof(_data), .buffer_size_tx = sizeof(_data),
             .crt_bundle_attach = esp_crt_bundle_attach
         };
 
         esp_http_client_handle_t client1 = esp_http_client_init(&config1);
         esp_http_client_set_header(client1, "Content-Type", "application/json");
         esp_http_client_set_post_field(client1, _data, strlen(_data));
         esp_err_t err1 = esp_http_client_perform(client1);
         if (err1 == ESP_OK) {
             ESP_LOGI(TAG, "Primary POST (Atom) success/status: %d!", esp_http_client_get_status_code(client1));
             post_state.atom_ok = true;
         } else {
             ESP_LOGW(TAG, "Primary POST failed (%d/%d): %s", post_state.atom_retry + 1, LOGGER_MAX_RETRIES, esp_err_to_name(err1));
             logger_putStringLog("Problem connecting to AtomIoT CMS");
             post_state.atom_retry++;
         }
         esp_http_client_cleanup(client1);
     }
 
     if (!post_state.zippy_ok && post_state.zippy_retry < LOGGER_MAX_RETRIES) {
         ESP_LOGI(TAG, "Sending data to Zippy endpoint");
         esp_http_client_config_t config2 = {
             .url = PRJ_CONFIG_ZIPPY_DATA_ENDPOINT, .method = HTTP_METHOD_POST,
             .transport_type = HTTP_TRANSPORT_OVER_SSL,
             .buffer_size = sizeof(_data), .buffer_size_tx = sizeof(_data),
             .crt_bundle_attach = esp_crt_bundle_attach
         };
         esp_http_client_handle_t client2 = esp_http_client_init(&config2);
         esp_http_client_set_header(client2, "Content-Type", "application/json");
         esp_http_client_set_post_field(client2, _data, strlen(_data));
         esp_err_t err2 = esp_http_client_perform(client2);
         if (err2 == ESP_OK) {
             ESP_LOGI(TAG, "Zippy POST success/status: %d", esp_http_client_get_status_code(client2));
             post_state.zippy_ok = true;
         } else {
             ESP_LOGW(TAG, "Zippy POST failed (%d/%d): %s", post_state.zippy_retry + 1, LOGGER_MAX_RETRIES, esp_err_to_name(err2));
             char log[256] = {0x00};
             snprintf(log, sizeof(log), "Zippy POST failed: %s", esp_err_to_name(err2));
             logger_putStringLog(log);
             post_state.zippy_retry++;
         }
         esp_http_client_cleanup(client2);
     }
 
     if (post_state.atom_ok && post_state.zippy_ok) {
         ESP_LOGI(TAG, "Both POSTs successful, archiving/removing log.");
         post_state.atom_ok = post_state.zippy_ok = post_state.initialized = false;
         post_state.atom_retry = post_state.zippy_retry = 0;
         if (SD_MMC.rename(LOG_STORE_PATH, LOG_SENT_PATH) == false) {
             SD_MMC.remove(LOG_STORE_PATH);
         }
     } else if (
         (post_state.atom_retry >= LOGGER_MAX_RETRIES && !post_state.atom_ok) ||
         (post_state.zippy_retry >= LOGGER_MAX_RETRIES && !post_state.zippy_ok)
     ) {
         ESP_LOGW(TAG, "Max retries reached for at least one endpoint. Will retry log from scratch next cycle.");
         post_state.atom_ok = post_state.zippy_ok = post_state.initialized = false;
         post_state.atom_retry = post_state.zippy_retry = 0;
     } else {
         ESP_LOGW(TAG, "Pending retry for one or both endpoints: Atom(%d/%d) Zippy(%d/%d)", post_state.atom_retry, LOGGER_MAX_RETRIES, post_state.zippy_retry, LOGGER_MAX_RETRIES);
     }
 }
 
 static void logger_send_wakeup_msg(void) {
     esp_reset_reason_t reset_reason = esp_reset_reason();
     char log[256] = {0x00};
     bool mcuCrash = true;
     bool wakeup = false;
     switch (reset_reason) {
     case ESP_RST_UNKNOWN:
         snprintf(log, sizeof(log), "Reset reason can not be determined");
         break;
     case ESP_RST_POWERON:
         snprintf(log, sizeof(log), "Reset due to power-on event");
         mcuCrash = false;
         break;
     case ESP_RST_EXT:
         snprintf(log, sizeof(log), "Reset by external pin (not applicable for ESP32)");
         break;
     case ESP_RST_SW:
         snprintf(log, sizeof(log), "Software reset via esp_restart");
         mcuCrash = false;
         break;
     case ESP_RST_PANIC:
         snprintf(log, sizeof(log), "Software reset due to exception/panic");
         break;
     case ESP_RST_INT_WDT:
         snprintf(log, sizeof(log), "Reset (software or hardware) due to interrupt watchdog");
         break;
     case ESP_RST_TASK_WDT:
         snprintf(log, sizeof(log), "Reset due to task watchdog");
         break;
     case ESP_RST_WDT:
         snprintf(log, sizeof(log), "Reset due to other watchdogs");
         break;
     case ESP_RST_DEEPSLEEP:
         snprintf(log, sizeof(log), "Reset after exiting deep sleep mode");
         mcuCrash = false;
         wakeup = true;
         break;
     case ESP_RST_BROWNOUT:
         snprintf(log, sizeof(log), "Brownout reset (software or hardware)");
         break;
     case ESP_RST_SDIO:
         snprintf(log, sizeof(log), "Reset over SDIO");
         break;
     default:
         snprintf(log, sizeof(log), "Reset reason undetermined");
     }
     logger_putStringLog(log);
     memset(log, 0x00, sizeof(log));
 
     if (mcuCrash) {
         tLogData dataPoint = { E_LOGGER_MCU_CRASH, 0, 1, {0} };
         dataPoint.data[0] = mcuCrash;
         logger_putData(dataPoint);
     }
     if (wakeup) {
         tLogData dataPoint = { E_LOGGER_WAKEUP, 0, 1, {0} };
         dataPoint.data[0] = wakeup;
         logger_putData(dataPoint);
     }
 
     esp_sleep_wakeup_cause_t wakeup_reason = esp_sleep_get_wakeup_cause();
 
     switch (wakeup_reason) {
     case ESP_SLEEP_WAKEUP_EXT0:
         snprintf(log, sizeof(log), "Wakeup caused by external signal using RTC_IO");
         break;
     case ESP_SLEEP_WAKEUP_EXT1:
         snprintf(log, sizeof(log), "Wakeup caused by external signal using RTC_CNTL");
         break;
     case ESP_SLEEP_WAKEUP_TIMER:
         snprintf(log, sizeof(log), "Wakeup caused by timer");
         break;
     case ESP_SLEEP_WAKEUP_TOUCHPAD:
         snprintf(log, sizeof(log), "Wakeup caused by touchpad");
         break;
     case ESP_SLEEP_WAKEUP_ULP:
         snprintf(log, sizeof(log), "Wakeup caused by ULP program");
         break;
     default:
         snprintf(log, sizeof(log), "Wakeup was not caused by deep sleep: %d\n", wakeup_reason);
         break;
     }
     logger_putStringLog(log);
 }
 
 static void logger_wakeupCleaner(void) {
     esp_reset_reason_t reset_reason = esp_reset_reason();
     switch (reset_reason) {
     case ESP_RST_UNKNOWN:
     case ESP_RST_POWERON:
     case ESP_RST_EXT:
     case ESP_RST_PANIC:
     case ESP_RST_INT_WDT:
     case ESP_RST_TASK_WDT:
     case ESP_RST_WDT:
     case ESP_RST_BROWNOUT:
     case ESP_RST_SDIO:
         ESP_LOGI(TAG, "Power ON wakeup needs cleanup of log. Cleaning up");
         SD_MMC.remove(LOG_STORE_PATH);
         break;
     default:
         break;
     }
 }
 
 static void leftButtonPressCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data) {
     tLogData dataPoint = { E_LOGGER_DATA_LEFT_BUTTON_PRESS, 0, 1, {0} };
     uint8_t value = buttonSm_getLeftButtonClick();
     dataPoint.data[0] = value;
     logger_putData(dataPoint);
 }
 static void rightButtonPressCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data) {
     tLogData dataPoint = { E_LOGGER_DATA_RIGHT_BUTTON_PRESS, 0, 1, {0} };
     uint8_t value = buttonSm_getRightButtonClick();
     dataPoint.data[0] = value;
     logger_putData(dataPoint);
 }
 static void systemErrCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data) {
     tLogData dataPoint = { E_LOGGER_DATA_ERROR_CODE, 0, 1, {0} };
     uint8_t value = systemSm_getSysError();
     dataPoint.data[0] = value;
     logger_putData(dataPoint);
 }
 static void chapterChangeCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data) {
     tLogData dataPoint = { E_LOGGER_DATA_SONG_NUMBER, 0, 1, {0} };
     uint8_t value = audioSm_getChapterPlaying();
     dataPoint.data[0] = value;
     logger_putData(dataPoint);
 }
 static void batteryLowCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data) {
     tLogData dataPoint = { E_LOGGER_DATA_BATTERY_VOLTS, 0, 1, {0} };
     uint8_t value = batterySm_getBatteryCharge();
     dataPoint.data[0] = value;
     logger_putData(dataPoint);
 }
 static void periodicCallback(TimerHandle_t xTimer) {
     tLogData dataPoint = { E_LOGGER_DATA_PERIODIC, 0, 0, {0} };
     logger_putData(dataPoint);
 }
 
 //--- Main Log Task ---//
 // Dequeue and flush ALL logs in the queue to SD as fast as possible.
 // Upload remains periodic and under upload conditions.
 static void log_task(void *pvParameters) {
     tLogData dataPoint = {E_LOGGER_DATA_NONE, 0, 0, {0}};
     uint16_t steps = 0;
     if (is_time_set()) {
         struct tm timeinfo;
         time_t nowSecs = time(NULL);
         gmtime_r(&nowSecs, &timeinfo);
         ESP_LOGI(TAG, "Current time: %s", asctime(&timeinfo));
     }
     logger_send_wakeup_msg();
     logger_wakeupCleaner();
 
     sm_notificationRegister(SM_NOTIFICATION_LEFT_BUTTON_CLICK, leftButtonPressCb);
     sm_notificationRegister(SM_NOTIFICATION_RIGHT_BUTTON_CLICK, rightButtonPressCb);
     sm_notificationRegister(SM_NOTIFICATION_WIFI_STATE, wifiStateCb);
     sm_notificationRegister(SM_NOTIFICATION_SYSTEM_ERROR, systemErrCb);
     //sm_notificationRegister(SM_NOTIFICATION_CHAPTER, chapterChangeCb);
     sm_notificationRegister(SM_NOTIFICATION_BATTERY_LOW, batteryLowCb);
 
     while (1)
     {
         if (systemSm_getScene() == E_SCENE_ID_SETUP) {
             vTaskDelay(pdMS_TO_TICKS(LOGGER_DELAY_MS));
             continue;
         }
 
         if (wifiSm_getState() == E_WIFI_STATE_CONNECTED && systemSm_getScene() == E_SCENE_ID_IDLE) {
             ESP_LOGD(TAG, "Getting time from NTP");
             setClock();
         }
 
         // <-- Here's the change: Flush ALL logs in the queue every cycle!
         while (xQueueReceive(logQueue, &dataPoint, 0) == pdPASS) {
             logger_storeObject(dataPoint);
         }
 
         if (steps >= LOGGER_SEND_STEPS && wifiSm_getState() == E_WIFI_STATE_CONNECTED &&
             systemSm_getScene() == E_SCENE_ID_IDLE && esp_get_free_heap_size() > LOGGER_MIN_HEAP) {
             logger_sendObject();
             steps = 0;
         }
         steps++;

         //publish payload according to timer frequency of software timerAdd commentMore actions
        //  if(mqtt_timer_status_publish)
        //  {
        //      logger_storeObject(dataPoint);
        //      mqtt_timer_status_publish = false;
        //  }

         vTaskDelay(pdMS_TO_TICKS(LOGGER_DELAY_MS));
     }
 }
 
 void logger_init(void) {
     esp_log_level_set("esp-x509-crt-bundle", ESP_LOG_ERROR);
     ESP_LOGI(TAG, "Starting logger...");
     logQueue = xQueueCreate(LOGGER_QUEUE_SIZE, sizeof(tLogData));
     if (logQueue == NULL) { ESP_LOGE(TAG, "Error in making log queue"); return; }
     xTaskCreatePinnedToCore(log_task, "log_task", 16384, NULL, 5, NULL, 1);
     TimerHandle_t xTimer = xTimerCreate("PeriodicTimer",
         pdMS_TO_TICKS(60000), pdTRUE, (void *)0, periodicCallback);
     xTimerStart(xTimer, 0);
 }
 
 //--- Logging API: All just push to queue ---//
 void logger_putStringLog(const char *log) {
     tLogData dataPoint = { E_LOGGER_DATA_STRING_LOG, 0, 0, {0} };
     size_t len = strlen(log);
     dataPoint.dataLen = (len > 255) ? 255 : len;
     memset(dataPoint.data, 0x00, sizeof(dataPoint.data));
     memcpy(dataPoint.data, log, dataPoint.dataLen);
     dataPoint.data[dataPoint.dataLen] = 0x00;
     logger_putData(dataPoint);
 }
 void logger_putRightKnobPosition(int32_t value) {
     tLogData dataPoint = { E_LOGGER_DATA_RIGHT_KNOB_POS, 0, sizeof(int32_t), {0} };
     dataPoint.data[0] = (uint8_t)(value & 0xFF);
     dataPoint.data[1] = (uint8_t)((value >> 8) & 0xFF);
     dataPoint.data[2] = (uint8_t)((value >> 16) & 0xFF);
     dataPoint.data[3] = (uint8_t)((value >> 24) & 0xFF);
     logger_putData(dataPoint);
 }
 void logger_putLeftKnobPosition(int32_t value) {
     tLogData dataPoint = { E_LOGGER_DATA_LEFT_KNOB_POS, 0, sizeof(int32_t), {0} };
     dataPoint.data[0] = (uint8_t)(value & 0xFF);
     dataPoint.data[1] = (uint8_t)((value >> 8) & 0xFF);
     dataPoint.data[2] = (uint8_t)((value >> 16) & 0xFF);
     dataPoint.data[3] = (uint8_t)((value >> 24) & 0xFF);
     logger_putData(dataPoint);
 }
 void logger_putRfid(uint64_t rfid_num, uint8_t song_num) {
     tLogData dataPoint = { E_LOGGER_DATA_RFID_TAG, 0, sizeof(uint64_t) + 1, {0} };
     memset(dataPoint.data, 0x00, sizeof(dataPoint.data));
     memcpy(dataPoint.data, &rfid_num, sizeof(uint64_t));
     dataPoint.data[8] = song_num;
     logger_putData(dataPoint);
 }
 void logger_putSongNumber(uint8_t song_num) {
     tLogData dataPoint = { E_LOGGER_DATA_SONG_NUMBER, 0, sizeof(uint8_t), {0} };
     dataPoint.data[0] = song_num;
     logger_putData(dataPoint);
 }
 void logger_putSleepStat() {
     tLogData dataPoint = { E_LOGGER_SLEEP, 0, 0, {0} };
     logger_putData(dataPoint);
 }
 void logger_putRfidDownloadState(uint64_t rfid_num, uint8_t chapter) {
     tLogData dataPoint = { E_LOGGER_DOWNLOAD_TRACK_DATA, 0, sizeof(uint64_t) + 1, {0} };
     memset(dataPoint.data, 0x00, sizeof(dataPoint.data));
     memcpy(dataPoint.data, &rfid_num, sizeof(uint64_t));
     dataPoint.data[8] = chapter;
     logger_putData(dataPoint);
 }