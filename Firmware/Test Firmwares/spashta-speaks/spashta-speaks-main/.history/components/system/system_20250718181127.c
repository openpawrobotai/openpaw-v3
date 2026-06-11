/**
 ********************************************************************************
 * @file        system.c
 * @ingroup     components
 * @brief       Intial System init and start
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 ********************************************************************************
 */
#include <stdlib.h>
#include "system.h"
#include "wifi_manager.h"
#include "model.h"
#include "sm_data.h"
#include "sm_notification.h"
#include "audio_manager.h"
#include "rfid_manager.h"
#include "ui_manager.h"
#include "logger.h"
#include "ota_manager.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <esp_log.h>
#include <esp_sleep.h>
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "display_manager.h"
#include "iot_button.h"
#include <Arduino.h>
#include "sd_card.h"
#include "esp_http_client.h"
#include "mqtt_manager.h"
#include "esp_ota_ops.h"

extern esp_http_client_handle_t _httpClient;

#define BUTTON_PIN_BITMASK(GPIO) (1ULL << GPIO) // 2 ^ GPIO_NUMBER in hex

static const char TAG[] = "system";

void check_for_rollback(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t ota_state;

    if(esp_ota_get_state_partition(running, &ota_state) == ESP_OK)
    {
        if(ota_state == ESP_OTA_IMG_PENDING_VERIFY)
        {
            esp_ota_mark_app_valid_cancel_rollback();
            ESP_LOGI(TAG, "esp_ota_mark_app_valid_cancel_rollback");
        }
    }
}

static void print_sw_version(void)
{
    char *version = (char *)calloc(PRJ_CONFIG_SW_VER_LEN, sizeof(char));
    if (versionSm_getVersionString(version))
    {
        ESP_LOGI(TAG, "Running software version: %s", version);
    }
    free(version);
}

#if PRJ_CONFIG_HW_VERSION == 3
static void system_goToSleep(void)
{
    // pull low the gpios to put to sleep
    gpio_set_level(PRJ_CONFIG_PERIPH_SHUTDOWN_PIN, 0);
    gpio_set_level(PRJ_CONFIG_POWER_SHUTDOWN_PIN, 0);
    gpio_set_level(PRJ_CONFIG_AMPL_SHDN, 0);

    // RTC isolation for the pins
    rtc_gpio_isolate(PRJ_CONFIG_PERIPH_SHUTDOWN_PIN);
    rtc_gpio_isolate(PRJ_CONFIG_POWER_SHUTDOWN_PIN);
    rtc_gpio_isolate(PRJ_CONFIG_AMPL_SHDN);

    sm_dataCommit();
}

static void system_wakeUp(void)
{
    rtc_gpio_hold_dis(PRJ_CONFIG_PERIPH_SHUTDOWN_PIN);
    rtc_gpio_hold_dis(PRJ_CONFIG_POWER_SHUTDOWN_PIN);
    rtc_gpio_hold_dis(PRJ_CONFIG_AMPL_SHDN);

    // Init GPIOs
    gpio_config_t periph_conf = {};
    periph_conf.mode = GPIO_MODE_OUTPUT;
    periph_conf.pull_down_en = true;
    periph_conf.pin_bit_mask = (1ULL << PRJ_CONFIG_PERIPH_SHUTDOWN_PIN);

    gpio_config(&periph_conf);

    gpio_config_t pwr_conf = {};
    pwr_conf.mode = GPIO_MODE_OUTPUT;
    pwr_conf.pull_down_en = true;
    pwr_conf.pin_bit_mask = (1ULL << PRJ_CONFIG_POWER_SHUTDOWN_PIN);

    gpio_config(&pwr_conf);

    gpio_config_t amp_conf = {};
    amp_conf.mode = GPIO_MODE_OUTPUT;
    amp_conf.pull_down_en = true;
    amp_conf.pin_bit_mask = (1ULL << PRJ_CONFIG_AMPL_SHDN);

    gpio_config(&amp_conf);
    // Pull the GPIO pins high
    gpio_set_level(PRJ_CONFIG_PERIPH_SHUTDOWN_PIN, 1);
    gpio_set_level(PRJ_CONFIG_POWER_SHUTDOWN_PIN, 1);
    gpio_set_level(PRJ_CONFIG_AMPL_SHDN, 1);

    vTaskDelay(pdMS_TO_TICKS(100));
}
static void usb_detect_cb(void *arg, void *data)
{
    button_event_t state = (button_event_t)data;
    if (state == BUTTON_PRESS_DOWN)
    {
        ESP_LOGI(TAG, "USB plugged in");
        batterySm_setCharging(true);
    }
    else if (state == BUTTON_PRESS_UP)
    {
        ESP_LOGI(TAG, "USB plugged out");
        batterySm_setCharging(false);
    }
}

static void system_usbEnable(void)
{
    // Setup USB detection GPIO
    button_config_t btn_cfg = {
        .type = BUTTON_TYPE_GPIO,
        .gpio_button_config = {
            .gpio_num = PRJ_CONFIG_POWER_USB_PIN,
            .active_level = 1,
        },
    };
    button_handle_t btn = iot_button_create(&btn_cfg);

    iot_button_register_cb(btn, BUTTON_PRESS_DOWN, usb_detect_cb, (void*)BUTTON_PRESS_DOWN);
    iot_button_register_cb(btn, BUTTON_PRESS_UP, usb_detect_cb, (void*)BUTTON_PRESS_UP);

    if (gpio_get_level(PRJ_CONFIG_POWER_USB_PIN) == 1)
    {
        ESP_LOGI(TAG, "USB plugged in");
        batterySm_setCharging(true);
    }
    else
    {
        ESP_LOGI(TAG, "USB plugged out");
        batterySm_setCharging(false);
    }
}
#endif

static void sleepHandler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    logger_putRfid(0, 0);
    audioManager_stopSong();
    systemSm_setScene(E_SCENE_ID_GOINGTOSLEEP);
    // OTA is not running
    logger_putStringLog("Going to sleep");
    logger_putSleepStat();
    displayManager_displayFrame(E_DISP_FRAME_GOINGTOSLEEP);
    // give time to send the message
    vTaskDelay(pdMS_TO_TICKS(PRJ_CONFIG_SLEEP_ADJUST_TIME_MS));
    // turn off display
    displayManager_turnOff();
#if PRJ_CONFIG_HW_VERSION == 3
    //! make peripherals go to sleep
    system_goToSleep();
#endif
    // Enable USB wakeup (active HIGH)
    esp_sleep_enable_ext0_wakeup(PRJ_CONFIG_POWER_USB_PIN, 1);
    rtc_gpio_pulldown_en(PRJ_CONFIG_POWER_USB_PIN);
    rtc_gpio_pullup_dis(PRJ_CONFIG_POWER_USB_PIN);

   // Unified wakeup configuration:
    uint64_t wakeup_pin_mask = BIT64(PRJ_CONFIG_PWR_SW);
    
    #if PRJ_CONFIG_RFID_DETECT_WAKEUP_EN == 1
        wakeup_pin_mask |= BUTTON_PIN_BITMASK(PRJ_CONFIG_RFID_DETECT);
    #endif
    
    // Configure wakeup pins once
    esp_sleep_enable_ext1_wakeup(wakeup_pin_mask, ESP_EXT1_WAKEUP_ANY_LOW);
    
    // Configure pull resistors consistently
    #if PRJ_CONFIG_RFID_DETECT_WAKEUP_EN == 1
        rtc_gpio_pulldown_dis(PRJ_CONFIG_RFID_DETECT);
        rtc_gpio_pullup_en(PRJ_CONFIG_RFID_DETECT);
    #endif
    
    rtc_gpio_pulldown_dis(PRJ_CONFIG_PWR_SW);
    rtc_gpio_pullup_en(PRJ_CONFIG_PWR_SW);

    #if PRJ_CONFIG_PERIODIC_WAKEUP_ENABLE == 1
        esp_sleep_enable_timer_wakeup(PRJ_CONFIG_PERIODIC_WAKEUP_HR * 60 * 60 * 1000 * 1000);
    #endif

    ESP_LOGI(TAG, "Going to sleep");
    // start sleeping
#if PRJ_CONFIG_DEEP_SLEEP_ENABLE == 1
    esp_deep_sleep_start();
#else
    esp_light_sleep_start();
#endif
}

static void sleepForceCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    if(buttonSm_getPowerButtonClick() == E_BUTTON_CLICK_MEDIUM)
    {
        buttonSm_clearPowerButtonClick();
        sleepHandler(NULL, "sleep", SM_NOTIFICATION_GO_TO_SLEEP, NULL);
    }
}

static void wifiSetupModeCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    if ((buttonSm_getLeftButtonClick() == E_BUTTON_CLICK_MEDIUM) && (buttonSm_getRightButtonClick() == E_BUTTON_CLICK_MEDIUM))
    {
        if((systemSm_getScene() == E_SCENE_ID_AUDIO_PLAYER))
        {
            audioSm_setPlayingTrack(false);
            rfidSm_tagAvailable(false);
            rfidSm_setCurrentTag(0);
             audioManager_stopSong(); 
             if (_httpClient != NULL)
            {
                esp_http_client_cleanup(_httpClient);
                _httpClient = NULL;
            }
        }
        // in setup mode
        systemSm_setScene(E_SCENE_ID_SETUP);
        buttonSm_clearLeftButtonClick();
        buttonSm_clearRightButtonClick();
    }
    else
    {
        // not in setup mode
        buttonSm_clearLeftButtonClick();
        buttonSm_clearRightButtonClick();
    }
}

static void batteryLowAlert(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    if (batterySm_isBatteryLow())
    {
        sleepHandler(NULL, "sleep", SM_NOTIFICATION_GO_TO_SLEEP, NULL);
    }
}

void system_init(void)
{
    //! Init model and start
    model_init();
#if PRJ_CONFIG_HW_VERSION == 3
    //! Wake up from sleep
    system_wakeUp();
    //! enable USB detection
    system_usbEnable();
#endif
    LOG_STATUS_JSON("systemInit", true);
    ESP_LOGI(TAG, "Starting battery percent %02.f", batterySm_getBatteryCharge());
    if(batterySm_getBatteryCharge() < PRJ_CONFIG_BATTERY_LOW_THRESHOLD && !batterySm_isCharging())
    {
        sleepHandler(NULL, "sleep", SM_NOTIFICATION_GO_TO_SLEEP, NULL);
        return;
    }

    //! print version
    print_sw_version();

    initArduino();
    if (ESP_OK != sd_card_init())
    {
        ESP_LOGE(TAG, "Error in SD card init, stopping audio init");
        systemSm_setSysError(E_SYS_ERR_SDCARD_INIT_FAILED);
        LOG_STATUS_JSON("sdCard", false);
        return;
    }
    LOG_STATUS_JSON("sdCard", true);
    ESP_ERROR_CHECK(esp_event_loop_create_default());
#if PRJ_CONFIG_ENABLE_WIFI == 1
    //! Starting WiFi Manager
    wifiManager_init();
    LOG_STATUS_JSON("wifiHardware", true);
#endif

    //! Start UI manager
    uiManager_init();
    // if(batterySm_isBatteryLow() && !batterySm_isCharging())
    // {
    //     ESP_LOGI(TAG, "Battery low; waking up only when put to charge");
    //     return;
    // }

    //! Start audio player
    audioManager_init();

    //! Start RFID management
    rfidManager_init();

#if PRJ_CONFIG_ENABLE_WIFI == 1 && PRJ_CONFIG_ENABLE_ATOM_IOT == 1
    //! Start Logging via Atom IOT
    logger_init();
#endif

#if PRJ_CONFIG_ENABLE_WIFI == 1 && PRJ_CONFIG_ENABLE_ATOM_IOT == 1 && PRJ_CONFIG_ENABLE_OTA == 1
    // //! Start OTA manager
    otaManager_init();
#endif

    //Start MQTT manager
    // mqtt_init();

    //Cancel the application firmware rollback if firmware reached here on first time boot after the OTA
    // check_for_rollback();

    sm_notificationRegister(SM_NOTIFICATION_GO_TO_SLEEP, sleepHandler);
    sm_notificationRegister(SM_NOTIFICATION_BATTERY_LOW, batteryLowAlert);
    sm_notificationRegister(SM_NOTIFICATION_WIFI_SETUP_MODE, wifiSetupModeCb);
    sm_notificationRegister(SM_NOTIFICATION_SYSTEM_FORCE_SLEEP, sleepForceCb);
    //...
}


static void configureBatteryManagement(void)
{
    ESP_LOGI(TAG, "Configuring battery management settings:");
    
    // Set hibernation threshold to minimum (0%)
    batterySm_setHibernationThreshold(0.0f);
    ESP_LOGI(TAG, "Hibernation Threshold: %.2f%%", 0.0f);
    
    // Set activity threshold to minimum (0V)
    batterySm_setActivityThreshold(0.0f);
    ESP_LOGI(TAG, "Activity Threshold: %.2f V", 0.0f);
    
    // Set reset voltage to 3.0V
    batterySm_setResetVoltage(3.0f);
    ESP_LOGI(TAG, "Reset Voltage: %.2f V", 3.0f);
    
    // Clear all alert flags
    batterySm_clearAlertFlag(batterySm_getAlertStatus());
    ESP_LOGI(TAG, "Cleared all alert flags");
    
    // Disable sleep mode
    batterySm_enableSleep(false);
    batterySm_sleep(false);
    ESP_LOGI(TAG, "Sleep mode disabled");
    
    // Set voltage alerts to appropriate levels
    batterySm_setAlertVoltages(2.5f, 4.2f);
    ESP_LOGI(TAG, "Voltage Alert Range: %.2f V to %.2f V", 2.5f, 4.2f);
    
    // Optional: Print current battery state
    float voltage = batterySm_getCellVoltage();
    float soc = batterySm_getCellPercent();
    ESP_LOGI(TAG, "Battery Voltage: %.2f V, SOC: %.2f%%", voltage, soc);
}