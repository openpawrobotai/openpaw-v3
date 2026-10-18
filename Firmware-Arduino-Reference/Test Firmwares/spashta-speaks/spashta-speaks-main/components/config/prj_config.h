/**
 ********************************************************************************
 * @file        prj_config.h
 * @ingroup     components
 * @brief       Project configurations for the system
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.   
 ********************************************************************************
 */

#ifndef PRJ_CONFIG_H
#define PRJ_CONFIG_H

#include <stdbool.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
*************************************************************
                        Sys Config
*************************************************************
*/
//                                      project.major.minor
#define PRJ_CONFIG_SW_VER_PROJECT       "000"
#define PRJ_CONFIG_SW_VER_MAJOR         "005"
#define PRJ_CONFIG_SW_VER_MINOR         "000"

#define PRJ_CONFIG_SW_VER_LEN           12
#define PRJ_CONFIG_DEVICE_ID_LEN        13

#define CONCATENATED_SW_VER             PRJ_CONFIG_SW_VER_PROJECT "." PRJ_CONFIG_SW_VER_MAJOR "." PRJ_CONFIG_SW_VER_MINOR
/*
* Defines the hardware version for the development kit
* SK Dev Kit = 0
* Spashta dev kit = 1
* Production hardware = 2
* Production hardware rev 2 = 3
*/
#define PRJ_CONFIG_HW_VERSION       3

// Turn on to have test features in development build; turn off in production
#define PRJ_CONFIG_DEV_TEST         0

// Enable/Disable CMS feature for testing
#define PRJ_CONFIG_ENABLE_CMS       1

// Enable wifi connectivity
#define PRJ_CONFIG_ENABLE_WIFI      1

// Enable/Disable Device hub connectivity
#define PRJ_CONFIG_ENABLE_ATOM_IOT        1

// Enable/Disable OTA via Device hub. Needs PRJ_CONFIG_ENABLE_ATOM_IOT to be enabled.
#define PRJ_CONFIG_ENABLE_OTA       0

// Enable/Disable audio downloader
#define PRJ_CONFIG_ENABLE_DOWNLOADER 1

// Play chapter header before playing chapter
#define PRJ_CONFIG_PLAY_CHAPTER_HEADER  0

#define PRJ_CONFIG_RADIO_MODE_ENABLE   1
#define PRJ_CONFIG_RADIO_TAG_ID     7777
#define PRJ_CONFIG_RADIO_MAX_CHANNELS   2
#define PRJ_CONFIG_INTR_SYS_TAG_ID (0xFFFF - 1)
#define PRJ_CONFIG_SHOW_AUDIO_PLAYBACK 1

#define PRJ_CONFIG_SLEEP_SOUNDS_ENABLE  1
#define PRJ_CONFIG_SLEEP_MAX_CHANNELS   2
#define PRJ_CONFIG_SLEEP_SOUND_TAG  8888

#define PRJ_CONFIG_I2C_MUTEX_DELAY   50
/*
*************************************************************
                        WiFi Config
*************************************************************
*/
/** @brief Defines the task priority of the WIFI manager.
 *
 * Tasks spawn by the manager will have a priority of WIFI_MANAGER_TASK_PRIORITY-1.
 * For this particular reason, minimum task priority is 1. It it highly not recommended to set
 * it to 1 though as the sub-tasks will now have a priority of 0 which is the priority
 * of freeRTOS' idle task.
 */
#define PRJ_CONFIG_WIFI_MANAGER_TASK_PRIORITY			    10
#define PRJ_CONFIG_WIFI_TASK_DELAY                          50

/** @brief Defines the auth mode as an access point
 *  Value must be of type wifi_auth_mode_t
 *  @see esp_wifi_types.h
 *  @warning if set to WIFI_AUTH_OPEN, passowrd me be empty. See DEFAULT_AP_PASSWORD.
 */
#define PRJ_CONFIG_WIFI_MANAGER_AP_AUTHMODE 				WIFI_AUTH_OPEN

#define PRJ_CONFIG_WIFI_MANAGER_AP_SSID 					"zippy"

/** @brief Defines access point's password.
 *	@warning In the case of an open access point, the password must be a null string "" or "\0" if you want to be verbose but waste one byte.
 *	In addition, the AP_AUTHMODE must be WIFI_AUTH_OPEN
 */
#define PRJ_CONFIG_WIFI_MANAGER_AP_PASSWORD 				"zippy"

/** @brief Defines the hostname broadcasted by mDNS */
#define PRJ_CONFIG_WIFI_MANAGER_HOSTNAME					"zippy"
#define PRJ_CONFIG_WIFI_CREDENTIALS_FILE                    "/wifi/wifi_credentials.json"
#define PRJ_CONFIG_WIFI_MAX_SAVED_NETWORKS                  10
#define PRJ_CONFIG_DEFAULT_WIFI_SSID_1                      "Zippy"
#define PRJ_CONFIG_DEFAULT_WIFI_PWD_1                       "24082408"
#define PRJ_CONFIG_DEFAULT_WIFI_SSID_2                      "Zippy"
#define PRJ_CONFIG_DEFAULT_WIFI_PWD_2                       "24082408"
#define PRJ_CONFIG_DEFAULT_WIFI_SSID_3                      "Zippy"
#define PRJ_CONFIG_DEFAULT_WIFI_PWD_3                       "24082408"

#define PRJ_CONFIG_DEFAULT_WIFI_SCAN_RETRY_TIMEOUT           6  //in seconds
/*
*************************************************************
                        Audio Config
*************************************************************
*/
/** @brief Defines the task priority of the Audio app.
 *
 * Tasks spawn by the audio app will have a priority of AUDIO_APP_TASK_PRIORITY-1.
 * For this particular reason, minimum task priority is 1. It it highly not recommended to set
 * it to 1 though as the sub-tasks will now have a priority of 0 which is the priority
 * of freeRTOS' idle task.
 */
#define PRJ_CONFIG_AUDIO_MANAGER_TASK_PRIORITY			    5

// Digital I/O used
#if PRJ_CONFIG_HW_VERSION == 0
    #define PRJ_CONFIG_AUDIO_BCLK        GPIO_NUM_42      // I2S bit clock io number   I2S_BCLK
    #define PRJ_CONFIG_AUDIO_WS          GPIO_NUM_2      // I2S word select io number    I2S_LRC
    #define PRJ_CONFIG_AUDIO_DOUT        GPIO_NUM_4      // I2S data out io number    I2S_DOUT
    #define PRJ_CONFIG_AUDIO_DIN         GPIO_NUM_NC     // I2S data in io number
#elif PRJ_CONFIG_HW_VERSION == 1
    #define PRJ_CONFIG_AUDIO_BCLK        GPIO_NUM_42      // I2S bit clock io number   I2S_BCLK
    #define PRJ_CONFIG_AUDIO_WS          GPIO_NUM_2      // I2S word select io number    I2S_LRC
    #define PRJ_CONFIG_AUDIO_DOUT        GPIO_NUM_4      // I2S data out io number    I2S_DOUT
    #define PRJ_CONFIG_AUDIO_DIN         GPIO_NUM_NC     // I2S data in io number
#elif PRJ_CONFIG_HW_VERSION == 2
    #define PRJ_CONFIG_AUDIO_BCLK        GPIO_NUM_39      // I2S bit clock io number   I2S_BCLK
    #define PRJ_CONFIG_AUDIO_WS          GPIO_NUM_41      // I2S word select io number    I2S_LRC
    #define PRJ_CONFIG_AUDIO_DOUT        GPIO_NUM_40      // I2S data out io number    I2S_DOUT
    #define PRJ_CONFIG_AUDIO_DIN         GPIO_NUM_NC     // I2S data in io number
#elif PRJ_CONFIG_HW_VERSION == 3
    #define PRJ_CONFIG_AUDIO_BCLK        GPIO_NUM_39      // I2S bit clock io number   I2S_BCLK
    #define PRJ_CONFIG_AUDIO_WS          GPIO_NUM_41      // I2S word select io number    I2S_LRC
    #define PRJ_CONFIG_AUDIO_DOUT        GPIO_NUM_40      // I2S data out io number    I2S_DOUT
    #define PRJ_CONFIG_AUDIO_DIN         GPIO_NUM_NC     // I2S data in io number
    #define PRJ_CONFIG_AMPL_SHDN         GPIO_NUM_6
#endif

// Enable/Disable text to speech feature
#define PRJ_CONFIG_AUDIO_TTS_ENABLE  0

// enable/disable Audio mono feature
#define PRJ_CONFIG_AUDIO_FORCE_MONO  1

// Max and min volume numbers
#define PRJ_CONFIG_AUDIO_MIN_VOLUME  1
#define PRJ_CONFIG_AUDIO_MED_VOLUME  4
#define PRJ_CONFIG_AUDIO_MAX_VOLUME  10

#define PRJ_CONFIG_AUDIO_MIN_CHAPTER  1
#define PRJ_CONFIG_AUDIO_MAX_CHAPTER  20

#define PRJ_CONFIG_AUDIO_DOWNLOADER_WAIT_TIME (1UL * 60UL * 2000UL) // 2 minutes
#define PRJ_CONFIG_AUDIO_DOWNLOADER_DELAY   1000   
#define PRJ_CONFIG_DOWNLOAD_INTR_FILES  1 
#define PRJ_CONFIG_INTR_FILES_CHECK_DELAY_MIN  30UL
#define PRJ_CONFIG_INTR_FILES_CHECK_COUNT   (PRJ_CONFIG_INTR_FILES_CHECK_DELAY_MIN * 60UL * 1000UL) / PRJ_CONFIG_AUDIO_DOWNLOADER_WAIT_TIME
#define PRJ_CONFIG_AUDIO_CMS_STATIC_LINK_HEADER "https://playzippy.s3.ap-south-1.amazonaws.com"
#define PRJ_CONFIG_AUDIO_CHAPTERS_API           "https://api.playzippy.com/api/user/rfid/chapters-count"
#define PRJ_CONFIG_AUDIO_RADIO_STATIC_LINK_HEADER "https://api.playzippy.com/api/user/radio/current/playlist"
#define PRJ_CONFIG_ZIPPY_DATA_ENDPOINT          "https://api.playzippy.com/api/user/save-log"
#define PRJ_CONFIG_AUDIO_SLEEP_API              "https://api.playzippy.com/api/user/sleep/playlist"
#define PRJ_CONFIG_PAUSE_PLAYBACK_CHAP_VALUE    99
/*
*************************************************************
                        SDCARD Config
*************************************************************
*/
#if PRJ_CONFIG_HW_VERSION == 0
    #define PRJ_CONFIG_SDCARD_SCK                   GPIO_NUM_15
    #define PRJ_CONFIG_SDCARD_MISO                  GPIO_NUM_14
    #define PRJ_CONFIG_SDCARD_MOSI                  GPIO_NUM_13
    #define PRJ_CONFIG_SDCARD_CS                    GPIO_NUM_16
#elif PRJ_CONFIG_HW_VERSION == 1
    #define PRJ_CONFIG_SDCARD_SCK                   GPIO_NUM_15
    #define PRJ_CONFIG_SDCARD_MISO                  GPIO_NUM_14
    #define PRJ_CONFIG_SDCARD_MOSI                  GPIO_NUM_13
    #define PRJ_CONFIG_SDCARD_CS                    GPIO_NUM_16
#elif PRJ_CONFIG_HW_VERSION == 2
    #define PRJ_CONFIG_SDCARD_SCK                   GPIO_NUM_15
    #define PRJ_CONFIG_SDCARD_MISO                  GPIO_NUM_14
    #define PRJ_CONFIG_SDCARD_MOSI                  GPIO_NUM_13
    #define PRJ_CONFIG_SDCARD_CS                    GPIO_NUM_16
#elif PRJ_CONFIG_HW_VERSION == 3
    #define PRJ_CONFIG_SDMMC_CLK_PIN                GPIO_NUM_36
    #define PRJ_CONFIG_SDMMC_CMD_PIN                GPIO_NUM_35
    #define PRJ_CONFIG_SDMMC_D0_PIN                 GPIO_NUM_37
    #define PRJ_CONFIG_SDMMC_D3_PIN                 GPIO_NUM_38
#endif

// location in SD card for internal files and folders
#define PRJ_CONFIG_SDCARD_INTERNALS_FOLDER      "/intr/"
// location in SD card for downloaded files and folders
#define PRJ_CONFIG_SDCARD_DOWNLOADS_FOLDER      "/dwnl/"


/*
*************************************************************
                        RFID Config
*************************************************************
*/
#if PRJ_CONFIG_HW_VERSION == 0
    #define PRJ_CONFIG_RFID_SCK                   GPIO_NUM_11
    #define PRJ_CONFIG_RFID_MISO                  GPIO_NUM_12
    #define PRJ_CONFIG_RFID_MOSI                  GPIO_NUM_17
    #define PRJ_CONFIG_RFID_SDA                   GPIO_NUM_10      // RFID SPI cs, called as SDA in module
#elif PRJ_CONFIG_HW_VERSION == 1
    #define PRJ_CONFIG_RFID_SCK                   GPIO_NUM_11
    #define PRJ_CONFIG_RFID_MISO                  GPIO_NUM_17
    #define PRJ_CONFIG_RFID_MOSI                  GPIO_NUM_12
    #define PRJ_CONFIG_RFID_SDA                   GPIO_NUM_10      // RFID SPI cs, called as SDA in module
#elif PRJ_CONFIG_HW_VERSION == 2
    #define PRJ_CONFIG_RFID_SCK                   GPIO_NUM_11
    #define PRJ_CONFIG_RFID_MISO                  GPIO_NUM_17
    #define PRJ_CONFIG_RFID_MOSI                  GPIO_NUM_12
    #define PRJ_CONFIG_RFID_SDA                   GPIO_NUM_10      // RFID SPI cs, called as SDA in module
#elif PRJ_CONFIG_HW_VERSION == 3
    #define PRJ_CONFIG_RFID_SCK                   GPIO_NUM_11
    #define PRJ_CONFIG_RFID_MISO                  GPIO_NUM_13
    #define PRJ_CONFIG_RFID_MOSI                  GPIO_NUM_12
    #define PRJ_CONFIG_RFID_SDA                   GPIO_NUM_10      // RFID SPI cs, called as SDA in module
    #define PRJ_CONFIG_RFID_DETECT                GPIO_NUM_14
#endif

#define PRJ_CONFIG_RFID_READ_VALUE_ENABLED        1
#define PRJ_CONFIG_RFID_KEY                       0xff, 0xff, 0xff, 0xff, 0xff, 0xff    // NXP classic key
#define PRJ_CONFIG_RFID_READ_BLOCK                4

/*
*************************************************************
                        UI Config
*************************************************************
*/
#define PRJ_CONFIG_BUTTON_DEBOUNCE_SHORT_TIME		30
#define PRJ_CONFIG_BUTTON_DEBOUNCE_MEDIUM_TIME		2000
#define PRJ_CONFIG_BUTTON_DEBOUNCE_LONG_TIME		10000
#define PRJ_CONFIG_BUTTON_DEBOUNCE_DOUBLE_CLICK		PRJ_CONFIG_BUTTON_DEBOUNCE_SHORT_TIME * 18

// Right rotary encoder
#if PRJ_CONFIG_HW_VERSION == 0
    #define PRJ_CONFIG_RIGHT_RE_CLK                GPIO_NUM_8
    #define PRJ_CONFIG_RIGHT_RE_DT                 GPIO_NUM_7
    #define PRJ_CONFIG_RIGHT_RE_SW                 GPIO_NUM_6
#elif PRJ_CONFIG_HW_VERSION == 1
    #define PRJ_CONFIG_RIGHT_RE_CLK                GPIO_NUM_8
    #define PRJ_CONFIG_RIGHT_RE_DT                 GPIO_NUM_7
    #define PRJ_CONFIG_RIGHT_RE_SW                 GPIO_NUM_6
#elif PRJ_CONFIG_HW_VERSION == 2
    #define PRJ_CONFIG_RIGHT_RE_CLK                GPIO_NUM_8
    #define PRJ_CONFIG_RIGHT_RE_DT                 GPIO_NUM_7
    #define PRJ_CONFIG_RIGHT_RE_SW                 GPIO_NUM_6
#elif PRJ_CONFIG_HW_VERSION == 3
    #define PRJ_CONFIG_RIGHT_RE_CLK                GPIO_NUM_42
    #define PRJ_CONFIG_RIGHT_RE_DT                 GPIO_NUM_48
    #define PRJ_CONFIG_RIGHT_RE_SW                 GPIO_NUM_47
#endif

// Flip reverses the clockwise and anti-clockwise behaviour
#if PRJ_CONFIG_HW_VERSION == 0
#define PRJ_CONFIG_RIGHT_RE_FLIP_ENABLE        false
#elif PRJ_CONFIG_HW_VERSION >= 1
#define PRJ_CONFIG_RIGHT_RE_FLIP_ENABLE        true
#endif

// Left rotary encoder
#if PRJ_CONFIG_HW_VERSION == 0
    #define PRJ_CONFIG_LEFT_RE_CLK                 GPIO_NUM_39
    #define PRJ_CONFIG_LEFT_RE_DT                  GPIO_NUM_41
    #define PRJ_CONFIG_LEFT_RE_SW                  GPIO_NUM_40
#elif PRJ_CONFIG_HW_VERSION == 1
    #define PRJ_CONFIG_LEFT_RE_CLK                 GPIO_NUM_39
    #define PRJ_CONFIG_LEFT_RE_DT                  GPIO_NUM_41
    #define PRJ_CONFIG_LEFT_RE_SW                  GPIO_NUM_40
#elif PRJ_CONFIG_HW_VERSION == 2
    #define PRJ_CONFIG_LEFT_RE_CLK                 GPIO_NUM_42
    #define PRJ_CONFIG_LEFT_RE_DT                  GPIO_NUM_2
    #define PRJ_CONFIG_LEFT_RE_SW                  GPIO_NUM_4
#elif PRJ_CONFIG_HW_VERSION == 3
    #define PRJ_CONFIG_LEFT_RE_CLK                 GPIO_NUM_21
    #define PRJ_CONFIG_LEFT_RE_DT                  GPIO_NUM_2
    #define PRJ_CONFIG_LEFT_RE_SW                  GPIO_NUM_1
#endif

// Flip reverses the clockwise and anti-clockwise behaviour
#define PRJ_CONFIG_LEFT_RE_FLIP_ENABLE         true

#if PRJ_CONFIG_HW_VERSION == 0
    #define PRJ_CONFIG_PWR_SW                      GPIO_NUM_38
#elif PRJ_CONFIG_HW_VERSION == 1
    // Power switch on the system
    #define PRJ_CONFIG_PWR_SW                      GPIO_NUM_38
#elif PRJ_CONFIG_HW_VERSION == 2
    // Power switch on the system
    #define PRJ_CONFIG_PWR_SW                      GPIO_NUM_38
#elif PRJ_CONFIG_HW_VERSION == 3
    // Power switch on the system
    #define PRJ_CONFIG_PWR_SW                      GPIO_NUM_4
#endif

#if PRJ_CONFIG_HW_VERSION == 0
    #define PRJ_CONFIG_DISPLAY_NUM                 2
    #define PRJ_CONFIG_DISPLAY_SDA_PIN             GPIO_NUM_47
    #define PRJ_CONFIG_DISPLAY_SCL_PIN             GPIO_NUM_18
    #define PRJ_CONFIG_DISPLAY_SDB_PIN             GPIO_NUM_21
#elif PRJ_CONFIG_HW_VERSION == 1
    #define PRJ_CONFIG_DISPLAY_NUM                 2
    #define PRJ_CONFIG_DISPLAY_SDA_PIN             GPIO_NUM_5
    #define PRJ_CONFIG_DISPLAY_SCL_PIN             GPIO_NUM_18
    #define PRJ_CONFIG_DISPLAY_SDB_PIN             GPIO_NUM_48
#elif PRJ_CONFIG_HW_VERSION == 2
    #define PRJ_CONFIG_DISPLAY_NUM                 2
    #define PRJ_CONFIG_DISPLAY_SDA_PIN             GPIO_NUM_5
    #define PRJ_CONFIG_DISPLAY_SCL_PIN             GPIO_NUM_18
    #define PRJ_CONFIG_DISPLAY_SDB_PIN             GPIO_NUM_48
#elif PRJ_CONFIG_HW_VERSION == 3
    #define PRJ_CONFIG_DISPLAY_NUM                 2
    #define PRJ_CONFIG_DISPLAY_SDA_PIN             GPIO_NUM_17
    #define PRJ_CONFIG_DISPLAY_SCL_PIN             GPIO_NUM_18
    #define PRJ_CONFIG_DISPLAY_SDB_PIN             GPIO_NUM_9
#endif

#define PRJ_CONFIG_DISPLAY_WIDTH               8
#define PRJ_CONFIG_DISPLAY_LENGTH              8

/*
*************************************************************
                        IoT Config
*************************************************************
*/
// https://api.atomiot.io/v1/data/create?app_id=01jdwv4fayvwb3tw1d62xw67f0&model_id=ping&apikey=d297476b3d021d492d4f427662b905f3
#define PRJ_CONFIG_ATOM_IOT_URL      "https://api.atomiot.io"
#define PRJ_CONFIG_ATOM_IOT_POST_API "/v1/data/create"
#define PRJ_CONFIG_ATOM_IOT_APP_ID   "01jdwv4fayvwb3tw1d62xw67f0"
#define PRJ_CONFIG_ATOM_IOT_MODEL_ID "ping"
#define PRJ_CONFIG_ATOM_IOT_API_KEY  "d297476b3d021d492d4f427662b905f3"
#define PRJ_CONFIG_ATOM_IOT_PING_MS   20000
#define PRJ_CONFIG_OTA_URL_MAX_LEN      512
#define PRJ_CONFIG_OTA_CHECK_DELAY_MS   30000
#define PRJ_CONFIG_OTA_MAX_RETRIES      3
#define PRJ_CONFIG_OTA_DETAIL_URL    "https://zippy-ota.s3.ap-south-1.amazonaws.com/zippy_ota.json"
#define PRJ_CONFIG_OTA_ADVANCE_DETAIL_URL    "https://zippy-ota.s3.ap-south-1.amazonaws.com/zippy_ota_advance.json"

// https://gateway.brokenatom.workers.dev/api/v1/program/getchapter/{rfid}/{chapter}?app_id=zippycms2--dev&apikey=72c0d2eef4937cf77b057517ca65376b
#define PRJ_CONFIG_CMS_URL              "https://gateway.brokenatom.workers.dev"
#define PRJ_CONFIG_CMS_APP_ID           "zippycms2--dev"
#define PRJ_CONFIG_CMS_API_KEY          "72c0d2eef4937cf77b057517ca65376b"

/*
*************************************************************
                        LP Config
*************************************************************
*/
#define PRJ_CONFIG_IDLE_TIMEOUT_TO_SLEEP_MIN     15       // 15mins
#define PRJ_CONFIG_SLEEP_ADJUST_TIME_MS          7000
#define PRJ_CONFIG_PERIODIC_WAKEUP_ENABLE        0
#define PRJ_CONFIG_PERIODIC_WAKEUP_HR            6       // wakeup in 6 hours
#define PRJ_CONFIG_DEEP_SLEEP_ENABLE             1       // 0 - light sleep, 1 - deep sleep
#define PRJ_CONFIG_RFID_DETECT_WAKEUP_EN         1
#if PRJ_CONFIG_HW_VERSION == 3
#define PRJ_CONFIG_PERIPH_SHUTDOWN_PIN           GPIO_NUM_15
#define PRJ_CONFIG_POWER_SHUTDOWN_PIN            GPIO_NUM_7
#endif
/*
*************************************************************
                        BMS Config
*************************************************************
*/
#define PRJ_CONFIG_BMS_TASK_DELAY                30000
#define PRJ_CONFIG_BATTERY_LOW_THRESHOLD         25
#define PRJ_CONFIG_BATTERY_LOW_DISP_THRESHOLD    30
#define PRJ_CONFIG_BATTERY_CHARGE_STREAMING_THRESHOLD   15
#define PRJ_GHOST_MODE_MAX_PERCENT              25
#define PRJ_CONFIG_BATTERY_MED_THRESHOLD         70
#define PRJ_CONFIG_BATTERY_UI_STEPS              100 / PRJ_CONFIG_DISPLAY_LENGTH
#if PRJ_CONFIG_HW_VERSION == 3
#define PRJ_CONFIG_BATTERY_VOLTAGE_PIN           GPIO_NUM_8     // ADC1 channel 7
#define PRJ_CONFIG_POWER_USB_PIN                 GPIO_NUM_16
#endif
#define PRJ_CONFIG_BATTERY_LOW_MV                3600
#define PRJ_CONFIG_BATTERY_ACTION_DISABLED_THRESHOLD 15.0f // e.g., 15%

#define LOG_STATUS_JSON(message, success)                                                 \
    do                                                                                    \
    {                                                                                     \
        char __deviceIdStr[PRJ_CONFIG_DEVICE_ID_LEN] = {0x00};                            \
        systemSm_getDeviceId(__deviceIdStr);                                              \
        char buffer[256] = {0x00};                                                                 \
        snprintf(buffer, sizeof(buffer), "\n\n{\"uid\":\"%s\",\"%s\":{\"status\":%s}}\n\n",   \
                 __deviceIdStr, message, (success) ? "true" : "false");                   \
        fwrite(buffer, 1, strlen(buffer), stdout);                                 \
    } while (0)

#ifdef __cplusplus
}
#endif

#endif /* PRJ_CONFIG_H */
