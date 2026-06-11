/**
 * @file        sm_data.c
 * @ingroup     components
 * @brief       System state model.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 */
#include <string.h>
#include <esp_mac.h>
#include "sm_data.h"
#include "internals/cache.h"
#include "sm_model.h"
#include "prj_config.h"
#include <nvs_flash.h>
#include "esp_log.h"

#define SM_NVS_NAMESPACE "sm"

void sm_dataInit(void)
{
    tSm_data model = cache_acquire();

    char verStr[PRJ_CONFIG_SW_VER_LEN] = {0};

    snprintf(verStr, PRJ_CONFIG_SW_VER_LEN,
             "%s.%s.%s",
             PRJ_CONFIG_SW_VER_PROJECT,
             PRJ_CONFIG_SW_VER_MAJOR,
             PRJ_CONFIG_SW_VER_MINOR);

    memcpy(model->version.versionString, verStr, PRJ_CONFIG_SW_VER_LEN);
    model->version.project = atoi(PRJ_CONFIG_SW_VER_PROJECT);
    model->version.major = atoi(PRJ_CONFIG_SW_VER_MAJOR);
    model->version.minor = atoi(PRJ_CONFIG_SW_VER_MINOR);

    uint8_t base_mac_addr[6] = {0};
    esp_read_mac(base_mac_addr, ESP_MAC_EFUSE_FACTORY);
    sprintf((char *)model->deviceId, "%02X%02X%02X%02X%02X%02X", base_mac_addr[0], base_mac_addr[1], base_mac_addr[2], base_mac_addr[3], base_mac_addr[4], base_mac_addr[5]);

    model->wifi.state = E_WIFI_STATE_NONE;

    model->rfid.available = false;
    model->rfid.tag = 0;

    model->ota.available = false;
    model->ota.running = false;
    memset(model->ota.url, 0x00, PRJ_CONFIG_OTA_URL_MAX_LEN);
    model->audio.volume = PRJ_CONFIG_AUDIO_MED_VOLUME;
    model->audio.pause = false;
    model->audio.playing = false;
    model->audio.chapterSelected = PRJ_CONFIG_AUDIO_MIN_CHAPTER;
    model->audio.chapterPlaying = PRJ_CONFIG_AUDIO_MIN_CHAPTER;
    model->audio.maxChapters = PRJ_CONFIG_AUDIO_MAX_CHAPTER;
    model->audio.playNextSignal = false;
    model->audio.playingTrack = false;
    model->audio.lastRfid = 0;
    model->audio.seek = 0;
    model->audio.resuming = false;
    model->audio.readyToDownload = false;

    model->bms.charging = false;
    model->bms.batteryPercent = 0.0;
    model->bms.batteryPercent_mv = 0;
    model->bms.batteryLow = false;

    model->scene = 0;
    model->dispFrame = E_DISP_FRAME_NONE;

    model->sysError = E_SYS_ERR_NONE;
    model->timeToSleep = 0;
    model->forceSleep = false;

    model->leftButtonClick = 0xFF;
    model->rightButtonClick = 0xFF;

    memset(model->registryList, 0x00, sizeof(model->registryList));

    nvs_handle_t sm_handle;
    esp_err_t err = nvs_open(SM_NVS_NAMESPACE, NVS_READWRITE, &sm_handle);
    if (err == ESP_OK)
    {
        nvs_get_u8(sm_handle, "volume", &(model->audio.volume));
        nvs_get_u16(sm_handle, "batteryMv", &(model->bms.batteryPercent_mv));
        uint8_t batteryPercent = 0;
        nvs_get_u8(sm_handle, "batteryCharge", &batteryPercent);
        model->bms.batteryPercent = (float)batteryPercent;
        nvs_close(sm_handle);
    }
    else
    {
        ESP_LOGE("sm", "Cannot open NVS to get");
    }

    // other init here
    cache_release();
}

void sm_dataCommit(void)
{
    tSm_data model = cache_acquire();
    nvs_handle_t sm_handle;
    esp_err_t err = nvs_open(SM_NVS_NAMESPACE, NVS_READWRITE, &sm_handle);
    if (err == ESP_OK)
    {
        nvs_set_u8(sm_handle, "volume", model->audio.volume);
        nvs_set_u16(sm_handle, "batteryMv", model->bms.batteryPercent_mv);
        uint8_t batteryPercent = (uint8_t)model->bms.batteryPercent;
        nvs_set_u8(sm_handle, "batteryCharge", batteryPercent);
        nvs_close(sm_handle);
    }
    else
    {
        ESP_LOGE("sm", "Cannot open NVS to commit");
    }
    cache_release();
}
