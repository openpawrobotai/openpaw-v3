/**
 ********************************************************************************
 * @file        wifi_manager.c
 * @ingroup     components
 * @brief       Manages WiFi connections and stores last 10 networks using cJSON on SD card.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 ********************************************************************************
 */

 #include <stdio.h>
 #include <string.h>
 #include <esp_wifi.h>
 #include <esp_netif.h>
 #include <freertos/FreeRTOS.h>
 #include <freertos/task.h>
 #include <esp_system.h>
 #include <esp_log.h>
 #include <lwip/ip4_addr.h>
 #include "esp_mac.h"
 #include "WiFiManager.h"
 #include "wifi_manager.h"
 #include "model.h"
 #include "sm_notification.h"
 #include "display_manager.h"
 #include "sd_card.h"
 #include "SD_MMC.h"
 #include "cJSON.h"
 #include "esp_http_client.h"
 
 extern esp_http_client_handle_t _httpClient;

 static WiFiManager wm;
 static const char *TAG = "wifi-man";
 
 static struct {
	 uint8_t attempts;
	 uint8_t max_attempts;
	 uint32_t next_attempt_time;
	 bool in_progress;
	 int ssid_index;
 } connection_state = {0};
 
 static const uint16_t retryDelays[] = {1, 2, 3, 4, 5, 10, 30, 60, 120, 180, 300}; // in seconds
 
 /**
  * @brief Clean up WiFi connection state
  */
 void cleanup_connection_state(void){
	 connection_state.in_progress = false;
	 connection_state.attempts = 0;
	 connection_state.ssid_index = 0;
	 connection_state.next_attempt_time = 0;
 }
 
 /**
  * @brief Loads saved WiFi credentials from SD card JSON file.
  */
 static cJSON *load_wifi_credentials(void)
 {
	 ESP_LOGI(TAG, "Loading WiFi credentials from file.");
 
	 File file = SD_MMC.open(PRJ_CONFIG_WIFI_CREDENTIALS_FILE, FILE_READ);
	 if (!file)
	 {
		 ESP_LOGW(TAG, "No WiFi credentials file found.");
		 return cJSON_CreateArray();
	 }
 
	 size_t file_size = file.size();
	 char *buffer = (char *)malloc(file_size + 1);
	 if (!buffer)
	 {
		 ESP_LOGE(TAG, "Failed to allocate memory for WiFi credentials");
		 file.close();
		 return cJSON_CreateArray();
	 }
 
	 size_t read_bytes = file.readBytes(buffer, file_size);
	 buffer[read_bytes] = '\0'; // Null-terminate the buffer
 
	 file.close();
 
	 cJSON *json = cJSON_Parse(buffer);
	 free(buffer);
 
	 return json ? json : cJSON_CreateArray();
 }
 
 /**
  * @brief Saves WiFi credentials to SD card JSON file.
  */
 static void save_wifi_credentials(cJSON *json)
 {
	 ESP_LOGI(TAG, "Saving WiFi credentials to file.");
 
	 // Ensure directory exists
	 if (!SD_MMC.exists("/wifi"))
	 {
		 ESP_LOGI(TAG, "Creating /wifi directory...");
		 if (!SD_MMC.mkdir("/wifi"))
		 {
			 ESP_LOGE(TAG, "Failed to create /wifi directory.");
			 return;
		 }
	 }
 
	 char *json_str = cJSON_Print(json);
	 if (!json_str)
	 {
		 ESP_LOGE(TAG, "Failed to serialize JSON.");
		 return;
	 }
 
	 File file = SD_MMC.open(PRJ_CONFIG_WIFI_CREDENTIALS_FILE, FILE_WRITE);
	 if (file)
	 {
		 file.write((uint8_t *)json_str, strlen(json_str));
		 file.close();
		 ESP_LOGI(TAG, "WiFi credentials saved successfully.");
	 }
	 else
	 {
		 ESP_LOGE(TAG, "Failed to open file for writing: %s", PRJ_CONFIG_WIFI_CREDENTIALS_FILE);
	 }
 
	 free(json_str);
 }
 
 /**
  * @brief Clears all saved WiFi credentials from the JSON file.
  */
 static void clear_wifi_credentials(void)
 {
	 File file = SD_MMC.open(PRJ_CONFIG_WIFI_CREDENTIALS_FILE, FILE_WRITE);
	 if (file)
	 {
		 file.print("[]"); // Write an empty JSON array
		 file.close();
		 ESP_LOGI(TAG, "Cleared all saved WiFi credentials.");
	 }
	 else
	 {
		 ESP_LOGW(TAG, "Failed to open credentials file for clearing.");
	 }
 }
 
 /**
  * @brief Adds or updates a WiFi credential in the JSON list, ensuring it remains sorted.
  */
 static void update_wifi_credentials(const char *ssid, const char *password)
 {
	 ESP_LOGI(TAG, "Updating WiFi credentials for SSID: %s", ssid);
	 cJSON *json = load_wifi_credentials();
	 cJSON *entry = NULL;
	 cJSON *new_list = cJSON_CreateArray();
 
	 // Insert new entry at the beginning
	 cJSON *new_entry = cJSON_CreateObject();
	 cJSON_AddStringToObject(new_entry, "ssid", ssid);
	 cJSON_AddStringToObject(new_entry, "password", password);
	 cJSON_AddItemToArray(new_list, new_entry);
 
	 // Add existing entries excluding duplicates
	 cJSON_ArrayForEach(entry, json)
	 {
		 if (strcmp(cJSON_GetObjectItem(entry, "ssid")->valuestring, ssid) != 0)
		 {
			 cJSON_AddItemToArray(new_list, cJSON_Duplicate(entry, 1));
		 }
	 }
 
	 // Trim list to last 10 networks
	 while (cJSON_GetArraySize(new_list) > PRJ_CONFIG_WIFI_MAX_SAVED_NETWORKS)
	 {
		 cJSON_DeleteItemFromArray(new_list, cJSON_GetArraySize(new_list) - 1);
	 }
 
	 save_wifi_credentials(new_list);
	 cJSON_Delete(json);
	 cJSON_Delete(new_list);
 }
 
  /**
  * @brief Adds or updates a WiFi credential in the JSON list, ensuring it remains sorted.
  */
 static void ap_start_cb(WiFiManager *myWiFiManager)
 {
	 wifiSm_setState(E_WIFI_STATE_CONNECTING);
	 displayManager_displayFrame(E_DISP_FRAME_WIFI);
	 ESP_LOGI(TAG, "AP started for WiFi setup");
 }
 
 /**
  * @brief Non-blocking: attempt to connect to saved WiFi credentials (no cJSON in state!).
  */
 static bool try_saved_wifi(void)
 {
	 uint32_t current_time = xTaskGetTickCount() * portTICK_PERIOD_MS;
	 connection_state.max_attempts = sizeof(retryDelays) / sizeof(retryDelays[0]);
 
	 // If we're in setup mode, abort
	 if (systemSm_getScene() == E_SCENE_ID_SETUP) {
		 if (connection_state.in_progress) {
			 ESP_LOGI(TAG, "Aborting WiFi connection attempt due to setup mode");
			 cleanup_connection_state();
			 if (_httpClient != NULL) {
				esp_http_client_cleanup(_httpClient);
				_httpClient = NULL;
			}
			 WiFi.disconnect(true); // Force disconnect and clear config
		 }
		 return false;
	 }
 
	 // Already connected
	 if (WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0,0,0,0)) {
		 if (connection_state.in_progress) {
			 ESP_LOGI(TAG, "WiFi already connected, cleaning up connection state");
			 cleanup_connection_state();
		 }
		 return false;
	 }
 
	 // Wait for next check if not time yet
	 if (connection_state.in_progress && current_time < connection_state.next_attempt_time) {
		 return true; // Still in progress
	 }
 
	 // On fresh start
	 if (!connection_state.in_progress) {
		 ESP_LOGI(TAG, "Starting non-blocking WiFi connection attempt");
		 connection_state.attempts = 0;
		 connection_state.in_progress = true;
		 connection_state.ssid_index = 0;
		 connection_state.next_attempt_time = current_time;
	 }
 
	 // Load credentials for THIS attempt only
	 cJSON *json = load_wifi_credentials();
	 if (!json || !cJSON_IsArray(json)) {
		 if (json) cJSON_Delete(json);
		 ESP_LOGW(TAG, "No valid saved WiFi credentials");
		 cleanup_connection_state();
		 wifiSm_setState(E_WIFI_STATE_DISCONNECTED);
		 return false;
	 }
	 int ssid_count = cJSON_GetArraySize(json);
 
	 if (ssid_count == 0) {
		 ESP_LOGW(TAG, "No saved networks to try");
		 cJSON_Delete(json);
		 cleanup_connection_state();
		 wifiSm_setState(E_WIFI_STATE_DISCONNECTED);
		 return false;
	 }
 
	 if (connection_state.ssid_index >= ssid_count) {
		 connection_state.attempts++;
		 if (connection_state.attempts >= connection_state.max_attempts) {
			 ESP_LOGW(TAG, "Failed to connect to any saved WiFi after %d attempts", connection_state.max_attempts);
			 cJSON_Delete(json);
			 cleanup_connection_state();
			 wifiSm_setState(E_WIFI_STATE_DISCONNECTED);
			 return false;
		 }
		 uint16_t waitSeconds = retryDelays[connection_state.attempts];
		 connection_state.next_attempt_time = current_time + (waitSeconds * 1000);
		 ESP_LOGW(TAG, "Tried all networks, next full retry in %d seconds...", waitSeconds);
		 connection_state.ssid_index = 0;
		 cJSON_Delete(json);
		 return true;
	 }
 
	 // Try current SSID
	 cJSON *entry = cJSON_GetArrayItem(json, connection_state.ssid_index);
	 cJSON *ssidItem = cJSON_GetObjectItem(entry, "ssid");
	 cJSON *pwdItem = cJSON_GetObjectItem(entry, "password");
 
	 if (!cJSON_IsString(ssidItem) || !cJSON_IsString(pwdItem)) {
		 ESP_LOGW(TAG, "Malformed JSON WiFi credential at index %d. Skipping...", connection_state.ssid_index);
		 connection_state.ssid_index++;
		 connection_state.next_attempt_time = current_time + 100; // Short delay before next try
		 cJSON_Delete(json);
		 return true;
	 }
 
	 const char *ssid = ssidItem->valuestring;
	 const char *password = pwdItem->valuestring;
 
	 ESP_LOGI(TAG, "Trying to connect to SSID[%d/%d]: %s",
		  connection_state.ssid_index + 1, ssid_count, ssid);
		if (_httpClient != NULL) {
		esp_http_client_cleanup(_httpClient);
		_httpClient = NULL;
	}
	 WiFi.disconnect(true); // Clear previous connection
	 WiFi.begin(ssid, password);
 
	 // Move to next SSID for next attempt
	 connection_state.ssid_index++;
 
	 // Next: try the next SSID after a couple seconds
	 connection_state.next_attempt_time = current_time + 2000;
	 cJSON_Delete(json);
 
	 return true;
 }
 
static void ap_end_cb(void)
{
	 ESP_LOGI(TAG, "AP mode ended, attempting last known WiFi connection");
	 if (wm.getConfigPortalActive())
	 {
		 wm.stopConfigPortal();
	 }
	 if(WiFi.getMode() & WIFI_AP)
	 {
		 WiFi.enableAP(false);
	 }
	 cleanup_connection_state(); // Ensure clean state before new attempt
	 if (!try_saved_wifi())
	 {
		 wifiSm_setState(E_WIFI_STATE_DISCONNECTED);
		 systemSm_setScene(E_SCENE_ID_IDLE);
		 displayManager_displayFrame(E_DISP_FRAME_WIFI);
	 }
 }
 
 static void wifi_connected_cb(void)
 {
	 update_wifi_credentials(WiFi.SSID().c_str(), WiFi.psk().c_str());
	 if (WiFi.localIP() != IPAddress(0,0,0,0))
	 {
		if (wm.getConfigPortalActive())
		{
			wm.stopConfigPortal();
		}
		if(WiFi.getMode() & WIFI_AP)
		{
			WiFi.enableAP(false);
		}
		
		// Patch: settle time for WiFi/TLS hardware
		vTaskDelay(pdMS_TO_TICKS(300));

		ESP_LOGI(TAG, "Connected to WiFi and stored credentials, IP: %s", WiFi.localIP().toString().c_str());
		cleanup_connection_state();
		wifiSm_setState(E_WIFI_STATE_CONNECTED);
		systemSm_setScene(E_SCENE_ID_IDLE);
		displayManager_displayFrame(E_DISP_FRAME_WIFI);
	 }
	 else
	 {
		 ESP_LOGW(TAG, "WiFi connected but no IP assigned yet!");
	 }
 }
 
 static void rightButtonCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
 {
	 if (E_SCENE_ID_AUDIO_PLAYER != systemSm_getScene())
	 {
		 if (BUTTON_CLICK_SINGLE == buttonSm_getRightButtonClick())
		 {
			displayManager_displayFrame(E_DISP_FRAME_WIFI);
			vTaskDelay(pdMS_TO_TICKS(300));
			systemSm_setScene(E_SCENE_ID_IDLE);
			if(wifiSm_getState()!=E_WIFI_STATE_RECONNECTING)
			{
				try_saved_wifi();
				ESP_LOGI(TAG, "Setting state to WiFi reconnecting");
				wifiSm_setState(E_WIFI_STATE_RECONNECTING);
			}
			else
			{
				wifiSm_setState(E_WIFI_STATE_DISCONNECTED);
			}
			buttonSm_clearRightButtonClick();
		 }
	 }
 }
 
 static void wtask(void *pvParameters)
 {
	 uint16_t taskDelay = PRJ_CONFIG_WIFI_TASK_DELAY;
	 wifiSm_setState(E_WIFI_STATE_DISCONNECTED);
	 wm.setConfigPortalBlocking(false);
	 wm.setConfigPortalTimeout(120);
	 wm.setHostname(PRJ_CONFIG_WIFI_MANAGER_HOSTNAME);
	 wm.setSaveConfigCallback(wifi_connected_cb);
 
	 update_wifi_credentials(PRJ_CONFIG_DEFAULT_WIFI_SSID_1, PRJ_CONFIG_DEFAULT_WIFI_PWD_1);
 
	 // Start initial connection attempt
	 try_saved_wifi();
 
	 sm_notificationRegister(SM_NOTIFICATION_RIGHT_BUTTON_CLICK, rightButtonCb);
 
	 while (true)
	 {
		 wm.process();
		 tWiFiStates currentState = wifiSm_getState();
 
		 if (connection_state.in_progress)
		 {
			 try_saved_wifi(); // Continue non-blocking connection attempt
		 }
 
		 if (systemSm_getScene() == E_SCENE_ID_SETUP)
		 {
			 if (currentState != E_WIFI_STATE_CONNECTING)
			 {
				 // Cleanly stop any ongoing connection attempts
				 cleanup_connection_state();
				 
				 // Initiate Wi-Fi AP mode
				 if (wm.getConfigPortalActive())
				 {
					 wm.stopConfigPortal();
				 }
				 if (_httpClient != NULL) {
					esp_http_client_cleanup(_httpClient);
					_httpClient = NULL;
				}
				 WiFi.disconnect(true);
				 wifiSm_setState(E_WIFI_STATE_CONNECTING);
				 wm.setAPCallback(ap_start_cb);
				 wm.setConfigPortalTimeoutCallback(ap_end_cb);
				 wm.setConfigPortalBlocking(false);
				 wm.setConfigPortalTimeout(120);
				 wm.startConfigPortal();
				 taskDelay = PRJ_CONFIG_WIFI_TASK_DELAY;
			 }
		 }
		 else
		 {
			 // Check if we need to start a new connection attempt
			 if ((currentState == E_WIFI_STATE_RECONNECTING ||
				  (currentState == E_WIFI_STATE_DISCONNECTED && WiFi.status() != WL_CONNECTED)) &&
				  !connection_state.in_progress)
			 {
				if (wm.getConfigPortalActive())
				{
					wm.stopConfigPortal();
				}
				if(WiFi.getMode() & WIFI_AP)
				{
					WiFi.enableAP(false);
				}
				 try_saved_wifi();
			 }
 
			 // Check connection status
			 if (WiFi.status() == WL_CONNECTED)
			 {
				 if (currentState != E_WIFI_STATE_CONNECTED && WiFi.localIP() != IPAddress(0,0,0,0))
				 {
					 wifiSm_setState(E_WIFI_STATE_CONNECTED);
					 displayManager_displayFrame(E_DISP_FRAME_WIFI);
					 taskDelay = PRJ_CONFIG_WIFI_TASK_DELAY * 20;
					  // Additional check to disable AP
					  if (wm.getConfigPortalActive())
					  {
						  wm.stopConfigPortal();
					  }
					  if(WiFi.getMode() & WIFI_AP)
					  {
						  WiFi.enableAP(false);
					  }
				}
			}
		}
		vTaskDelay(pdMS_TO_TICKS(taskDelay));
	}
}
 
 void wifiManager_init(void)
 {
	 esp_log_level_set("wifi", ESP_LOG_WARN);
	 esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
	 esp_wifi_set_max_tx_power(8);
	 wm.setCaptivePortalEnable(false);
	 xTaskCreatePinnedToCore(wtask, "wifitask", 8192, NULL, PRJ_CONFIG_WIFI_MANAGER_TASK_PRIORITY, NULL, 1);
 }