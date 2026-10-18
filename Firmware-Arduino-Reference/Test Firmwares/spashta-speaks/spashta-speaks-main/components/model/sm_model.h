/**
 * @file        sm_model.h
 * @ingroup     components
 * @brief       System state model's model data.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 */
#ifndef SM_MODEL_H
#define SM_MODEL_H
#include <stdbool.h>
#include <inttypes.h>
#include "prj_config.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        E_WIFI_STATE_NONE,
        E_WIFI_STATE_CONNECTED,
        E_WIFI_STATE_DISCONNECTED,
        E_WIFI_STATE_CONNECTING,
        E_WIFI_STATE_RECONNECTING,
        E_WIFI_STATE_ERROR,
        E_WIFI_STATE_MAX,
    } tWiFiStates;

    typedef struct
    {
        char versionString[PRJ_CONFIG_SW_VER_LEN];
        uint16_t project;
        uint16_t major;
        uint16_t minor;
    } tSysVersion;

    typedef struct
    {
        tWiFiStates state;
    } tWiFi;

    typedef struct
    {
        bool available;
        uint64_t tag;
    } tRfid;

    typedef struct
    {
        bool available;
        bool running;
        char url[PRJ_CONFIG_OTA_URL_MAX_LEN];
    } tOta;

    typedef struct
    {
        bool charging;
        float batteryPercent;
        uint16_t batteryPercent_mv;
        bool batteryLow;
    } tBms;

    typedef struct
    {
        uint8_t volume;
        bool pause;
        bool playing;
        uint8_t chapterPlaying;
        uint8_t chapterSelected;
        uint64_t lastRfid;
        uint32_t seek;
        uint8_t maxChapters;
        bool playingTrack;
        bool playNextSignal;
        bool resuming;
        bool readyToDownload;
        bool error;
    } tAudio;

    typedef struct
    {
        uint32_t oldValue;
        uint32_t currentValue;
    } tSmNotifyRegistry;

    typedef enum
    {
        SM_NOTIFICATION_NONE,
        SM_NOTIFICATION_VOLUME,
        SM_NOTIFICATION_CHAPTER,
        SM_NOTIFICATION_PAUSE_RESUME,
        SM_NOTIFICATION_PLAY_NEXT,
        SM_NOTIFICATION_RFID_AVAILABLE,
        SM_NOTIFICATION_LEFT_BUTTON_CLICK,
        SM_NOTIFICATION_RIGHT_BUTTON_CLICK,
        SM_NOTIFICATION_OTA_AVAILABLE,
        SM_NOTIFICATION_OTA_RUNNING,
        SM_NOTIFICATION_WIFI_STATE,
        SM_NOTIFICATION_WIFI_SETUP_MODE,
        SM_NOTIFICATION_GO_TO_SLEEP,
        SM_NOTIFICATION_BATTERY_CHARGING,
        SM_NOTIFICATION_BATTERY_LOW,
        SM_NOTIFICATION_SYSTEM_ERROR,
        SM_NOTIFICATION_SYSTEM_FORCE_SLEEP,
        SM_NOTIFICATION_MAX,
    } eSmNotification_types;

    typedef enum
    {
        BUTTON_CLICK_SINGLE = 0,
        BUTTON_CLICK_MEDIUM,
        BUTTON_CLICK_LONG,
        BUTTON_CLICK_DOUBLE,
        BUTTON_CLICK_MAX
    } button_click_e;

    typedef enum
    {
        E_SCENE_ID_IDLE,
        E_SCENE_ID_SETUP,
        E_SCENE_ID_AUDIO_PLAYER,
        E_SCENE_ID_OTA_RUNNING,
        E_SCENE_ID_CHARGING,
        E_SCENE_ID_BATTERY_LOW,
        E_SCENE_ID_DOWNLOADING_AUDIO,
        E_SCENE_ID_GOINGTOSLEEP,
        E_SCENE_ID_MAX
    } eSceneId;

    typedef enum
    {
        E_BUTTON_CLICK_SINGLE = 0,
        E_BUTTON_CLICK_MEDIUM,
        E_BUTTON_CLICK_LONG,
        E_BUTTON_CLICK_DOUBLE,
        E_BUTTON_CLICK_MAX
    } eButtonClick;

    typedef enum
    {
        E_SYS_ERR_NONE,
        E_SYS_ERR_RFID_INIT_FAILED,
        E_SYS_ERR_DISPLAY_INIT_FAILED,
        E_SYS_ERR_SDCARD_INIT_FAILED,
        E_SYS_ERR_AUDIO_INIT_FAILED,
        E_SYS_ERR_RIGHT_KNOB_INIT_FAILED,
        E_SYS_ERR_LEFT_KNOB_INIT_FAILED,
        E_SYS_ERR_BMS_INIT_FAILED,
        E_SYS_ERR_RFID_RUNTIME_FAILED,
        E_SYS_ERR_DISPLAY_RUNTIME_FAILED,
        E_SYS_ERR_SDCARD_RUNTIME_FAILED,
        E_SYS_ERR_AUDIO_RUNTIME_FAILED,
        E_SYS_ERR_RIGHT_KNOB_RUNTIME_FAILED,
        E_SYS_ERR_LEFT_KNOB_RUNTIME_FAILED,
        E_SYS_ERR_BMS_RUNTIME_FAILED,
        E_SYS_ERR_UNKNOWN,
        E_SYS_ERR_UNDEFINED
    } tSystemError;

    typedef enum
    {
        E_DISP_FRAME_NONE,
        E_DISP_FRAME_VOLUME,
        E_DISP_FRAME_CHAPTER,
        E_DISP_FRAME_ZIPPY,
        E_DISP_FRAME_GOINGTOSLEEP,
        E_DISP_FRAME_PAUSE_PLAY,
        E_DISP_FRAME_NEXT_CHAPTER,
        E_DISP_FRAME_PREV_CHAPTER,
        E_DISP_FRAME_WIFI,
        E_DISP_FRAME_CHARGING,
        E_DISP_FRAME_OTA_COMPLETE,
        E_DISP_FRAME_BATT_LEVEL,
        E_DISP_FRAME_AUDIO_PLAYER,
        E_DISP_FRAME_IDLE_SCREEN,
        E_DISP_FRAME_CARD_REMOVAL,
        E_DISP_FRAME_LOW_BATTERY,
        E_DISP_FRAME_SYS_INFO,
        E_DISP_FRAME_WIFI_DISCONNECTED_STATIC,
        E_DISP_FRAME_WIFI_CONNECTED_STATIC,
        E_DISP_FRAME_AUDIO_DOWNLOAD,
        E_DISP_FRAME_MAX,
    } eDispFrame;

    //! state model data
    typedef struct sSm_data
    {
        tSysVersion version;
        char deviceId[PRJ_CONFIG_DEVICE_ID_LEN];
        tWiFi wifi;
        tRfid rfid;
        tOta ota;
        tAudio audio;
        tBms bms;
        eSceneId scene;
        eDispFrame dispFrame;
        eButtonClick rightButtonClick;
        eButtonClick leftButtonClick;
        eButtonClick powerButtonClick;
        tSmNotifyRegistry registryList[SM_NOTIFICATION_MAX];
        uint32_t timeToSleep;
        bool forceSleep;
        tSystemError sysError;
    } tSm;

#ifdef __cplusplus
}
#endif

#endif /* SM_MODEL_H */
