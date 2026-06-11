/**
 * @file        model.c
 * @ingroup     components
 * @brief       State model interface (top level).
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 * @{
 */
#include <stddef.h>
#include <string.h>
#include "model.h"
#include "internals/cache.h"
#include "sm_data.h"
#include "prj_config.h"
#include "sm_notification.h"

void model_init(void)
{
    // initialise the state cache
    cache_init();

    // initialise state model data
    sm_dataInit();

    // start sm notification registry
    sm_notificationInit();
}

void wifiSm_setState(tWiFiStates state)
{
    tSm_data model = cache_acquire();
    model->wifi.state = state;
    cache_release();
}

tWiFiStates wifiSm_getState(void)
{
    tWiFiStates state = E_WIFI_STATE_NONE;
    tSm_data model = cache_acquire();
    state = model->wifi.state;
    cache_release();

    return state;
}

void rfidSm_tagAvailable(bool available)
{
    tSm_data model = cache_acquire();
    model->rfid.available = available;
    cache_release();
}

bool rfidSm_isTagAvailable(void)
{
    bool avail = false;
    tSm_data model = cache_acquire();
    avail = model->rfid.available;
    cache_release();
    return avail;
}

void rfidSm_setCurrentTag(uint64_t tag)
{
    tSm_data model = cache_acquire();
    model->rfid.tag = tag;
    cache_release();
}

uint64_t rfidSm_getCurrentTag(void)
{
    uint64_t tag = 0;
    tSm_data model = cache_acquire();
    tag = model->rfid.tag;
    cache_release();
    return tag;
}

void otaSm_setAvailable(bool avail)
{
    tSm_data model = cache_acquire();
    model->ota.available = avail;
    cache_release();
}

bool otaSm_isAvailable(void)
{
    bool avail = false;
    tSm_data model = cache_acquire();
    avail = model->ota.available;
    cache_release();
    return avail;
}

void otaSm_setRunning(bool running)
{
    tSm_data model = cache_acquire();
    model->ota.running = running;
    cache_release();
}

bool otaSm_isRunning(void)
{
    bool running = false;
    tSm_data model = cache_acquire();
    running = model->ota.running;
    cache_release();
    return running;
}

void otaSm_setUrl(char *url, uint16_t len)
{
    if (url == NULL)
    {
        return;
    }
    tSm_data model = cache_acquire();
    memset(model->ota.url, 0x00, PRJ_CONFIG_OTA_URL_MAX_LEN);
    memcpy(model->ota.url, url, len);
    cache_release();
}

bool otaSm_getUrl(char *url)
{
    bool ret = false;
    if (url != NULL)
    {
        tSm_data model = cache_acquire();
        uint16_t len = strlen(model->ota.url);
        if (len != 0)
        {
            memset(url, 0x00, PRJ_CONFIG_OTA_URL_MAX_LEN);
            memcpy(url, model->ota.url, len);
            ret = true;
        }
        cache_release();
    }
    return ret;
}

bool versionSm_getVersionString(char *version)
{
    bool ret = false;
    if (NULL != version)
    {
        tSm_data model = cache_acquire();
        memset(version, 0x00, PRJ_CONFIG_SW_VER_LEN);
        memcpy(version, model->version.versionString, PRJ_CONFIG_SW_VER_LEN);
        cache_release();
        ret = true;
    }
    return ret;
}

bool systemSm_getDeviceId(char *deviceId)
{
    bool ret = false;
    if (NULL != deviceId)
    {
        tSm_data model = cache_acquire();
        memset(deviceId, 0x00, PRJ_CONFIG_DEVICE_ID_LEN);
        memcpy(deviceId, model->deviceId, PRJ_CONFIG_DEVICE_ID_LEN);
        cache_release();
        ret = true;
    }
    return ret;
}

void systemSm_setSysError(tSystemError err)
{
    tSm_data model = cache_acquire();
    model->sysError = err;
    cache_release();
}

tSystemError systemSm_getSysError(void)
{
    tSystemError ret = E_SYS_ERR_NONE;
    tSm_data model = cache_acquire();
    ret = model->sysError;
    cache_release();
    return ret;
}

void audioSm_volumeInc(void)
{
    tSm_data model = cache_acquire();
    if (model->audio.volume < PRJ_CONFIG_AUDIO_MAX_VOLUME)
    {
        model->audio.volume++;
    }
    cache_release();
}

void audioSm_volumeDecr(void)
{
    tSm_data model = cache_acquire();
    if (model->audio.volume > PRJ_CONFIG_AUDIO_MIN_VOLUME)
    {
        model->audio.volume--;
    }
    cache_release();
}

uint8_t audioSm_getVolume(void)
{
    uint8_t vol = PRJ_CONFIG_AUDIO_MED_VOLUME;
    tSm_data model = cache_acquire();
    vol = model->audio.volume;
    cache_release();
    return vol;
}

void audioSm_togglePause(void)
{
    tSm_data model = cache_acquire();
    model->audio.pause = !model->audio.pause;
    cache_release();
}

void audioSm_setPaused(bool pause)
{
    tSm_data model = cache_acquire();
    model->audio.pause = pause;
    cache_release();
}

bool audioSm_isPaused(void)
{
    bool paused = false;
    tSm_data model = cache_acquire();
    paused = model->audio.pause;
    cache_release();
    return paused;
}

void audioSm_setReadyToDownload(bool ready)
{
    tSm_data model = cache_acquire();
    model->audio.readyToDownload = ready;
    cache_release();
}

bool audioSm_isReadyToDownload(void)
{
    bool ready = false;
    tSm_data model = cache_acquire();
    ready = model->audio.readyToDownload;
    cache_release();
    return ready;
}

bool audioSm_isPlaying(void)
{
    bool playing = false;
    tSm_data model = cache_acquire();
    playing = model->audio.playing;
    cache_release();
    return playing;
}

void audioSm_setPlaying(bool playing)
{
    tSm_data model = cache_acquire();
    model->audio.playing = playing;
    cache_release();
}

void systemSm_setScene(uint8_t scene)
{
    tSm_data model = cache_acquire();
    model->scene = scene;
    cache_release();
}

uint8_t systemSm_getScene(void)
{
    uint8_t scene = 0;
    tSm_data model = cache_acquire();
    scene = model->scene;
    cache_release();
    return scene;
}

void buttonSm_setRightButtonClick(uint8_t click)
{
    tSm_data model = cache_acquire();
    model->rightButtonClick = click;
    cache_release();
}

uint8_t buttonSm_getRightButtonClick(void)
{
    uint8_t click = 0;
    tSm_data model = cache_acquire();
    click = model->rightButtonClick;
    cache_release();
    return click;
}

void buttonSm_clearRightButtonClick(void)
{
    tSm_data model = cache_acquire();
    model->rightButtonClick = 0xFF;
    cache_release();
}

void buttonSm_setLeftButtonClick(uint8_t click)
{
    tSm_data model = cache_acquire();
    model->leftButtonClick = click;
    cache_release();
}

uint8_t buttonSm_getLeftButtonClick(void)
{
    uint8_t click = 0;
    tSm_data model = cache_acquire();
    click = model->leftButtonClick;
    cache_release();
    return click;
}

void buttonSm_clearLeftButtonClick(void)
{
    tSm_data model = cache_acquire();
    model->leftButtonClick = 0xFF;
    cache_release();
}


void buttonSm_setPowerButtonClick(uint8_t click)
{
    tSm_data model = cache_acquire();
    model->powerButtonClick = click;
    cache_release();
}

uint8_t buttonSm_getPowerButtonClick(void)
{
    uint8_t click = 0;
    tSm_data model = cache_acquire();
    click = model->powerButtonClick;
    cache_release();
    return click;
}

void buttonSm_clearPowerButtonClick(void)
{
    tSm_data model = cache_acquire();
    model->powerButtonClick = 0xFF;
    cache_release();
}

void audioSm_chapterInc(void)
{
    tSm_data model = cache_acquire();
    if (model->audio.chapterSelected < model->audio.maxChapters)
    {
        model->audio.chapterSelected++;
    }
    else
    {
        model->audio.chapterSelected = PRJ_CONFIG_AUDIO_MIN_CHAPTER;
    }
    cache_release();
}

void audioSm_chapterDecr(void)
{
    tSm_data model = cache_acquire();
    if (model->audio.chapterSelected == PRJ_CONFIG_AUDIO_MIN_CHAPTER)
    {
        model->audio.chapterSelected = model->audio.maxChapters;
    }
    else
    {
        model->audio.chapterSelected--;
    }
    cache_release();
}

void audioSm_resetChapter(void)
{
    tSm_data model = cache_acquire();
    model->audio.chapterSelected = 1;
    model->audio.chapterPlaying = 1;
    cache_release();
}

void audioSm_setPlayingChapterNum(uint8_t chap)
{
    tSm_data model = cache_acquire();
    model->audio.chapterPlaying = chap;
    cache_release();
}

void audioSm_setError(bool err)
{
    tSm_data model = cache_acquire();
    model->audio.error = err;
    cache_release();
}

bool audioSm_isError(void)
{
    bool err = false;
    tSm_data model = cache_acquire();
    err = model->audio.error;
    cache_release();
    return err;
}

void audioSm_setSelectedChapterNum(uint8_t chap)
{
    tSm_data model = cache_acquire();
    model->audio.chapterSelected = chap;
    cache_release();
}

uint8_t audioSm_getChapterPlaying(void)
{
    uint8_t chapter = 0;
    tSm_data model = cache_acquire();
    chapter = model->audio.chapterPlaying;
    cache_release();
    return chapter;
}

uint8_t audioSm_getChapterSelected(void)
{
    uint8_t chapter = 0;
    tSm_data model = cache_acquire();
    chapter = model->audio.chapterSelected;
    cache_release();
    return chapter;
}

void audioSm_setPlayingTrack(bool playing)
{
    tSm_data model = cache_acquire();
    model->audio.playingTrack = playing;
    cache_release();
}

bool audioSm_isPlayingTrack(void)
{
    bool playing = false;
    tSm_data model = cache_acquire();
    playing = model->audio.playingTrack;
    cache_release();
    return playing;
}

void audioSm_setPlayNext(bool next)
{
    tSm_data model = cache_acquire();
    model->audio.playNextSignal = next;
    cache_release();
}

bool audioSm_toPlayNext(void)
{
    bool next = false;
    tSm_data model = cache_acquire();
    next = model->audio.playNextSignal;
    cache_release();
    return next;
}

void audioSm_setMaxChapters(uint8_t chap)
{
    tSm_data model = cache_acquire();
    model->audio.maxChapters = chap;
    cache_release();
}

uint8_t audioSm_getMaxChapters(void)
{
    uint8_t chaps = 0;
    tSm_data model = cache_acquire();
    chaps = model->audio.maxChapters;
    cache_release();
    return chaps;
}

void audioSm_resetMaxChapters(void)
{
    tSm_data model = cache_acquire();
    model->audio.maxChapters = PRJ_CONFIG_AUDIO_MAX_CHAPTER;
    cache_release();
}

void audioSm_setSeek(uint32_t seek)
{
    tSm_data model = cache_acquire();
    model->audio.seek = seek;
    cache_release();
}

uint32_t audioSm_getSeek(void)
{
    uint16_t seek = 0;
    tSm_data model = cache_acquire();
    seek = model->audio.seek;
    cache_release();
    return seek;
}

void audioSm_resetSeek(void)
{
    tSm_data model = cache_acquire();
    model->audio.seek = 0;
    cache_release();
}

void audioSm_setLastRfid(uint64_t rfid)
{
    tSm_data model = cache_acquire();
    model->audio.lastRfid = rfid;
    cache_release();
}

uint64_t audioSm_getLastRfid(void)
{
    uint64_t lastRfid = 0;
    tSm_data model = cache_acquire();
    lastRfid = model->audio.lastRfid;
    cache_release();
    return lastRfid;
}

void audioSm_resetLastRfid(void)
{
    tSm_data model = cache_acquire();
    model->audio.lastRfid = 0;
    cache_release();
}

void audioSm_setResume(bool resuming)
{
    tSm_data model = cache_acquire();
    model->audio.resuming = resuming;
    cache_release();
}

bool audioSm_isResuming(void)
{
    bool resume = false;
    tSm_data model = cache_acquire();
    resume = model->audio.lastRfid;
    cache_release();
    return resume;
}

void systemSm_incSleepTimer(uint16_t ms)
{
    tSm_data model = cache_acquire();
    model->timeToSleep += ms;
    cache_release();
}

void systemSm_forceToSleep(void)
{
    tSm_data model = cache_acquire();
    model->forceSleep = true;
    cache_release();
}

void batterySm_setCharging(bool state)
{
    tSm_data model = cache_acquire();
    model->bms.charging = state;
    cache_release();
}

bool batterySm_isCharging(void)
{
    bool state = false;
    tSm_data model = cache_acquire();
    state = model->bms.charging;
    cache_release();
    return state;
}

void batterySm_setBatteryCharge(float charge)
{
    tSm_data model = cache_acquire();
    if (charge > 100.0)
    {
        charge = 100.0;
    }
    model->bms.batteryPercent = charge;
    cache_release();
}

float batterySm_getBatteryCharge(void)
{
    float charge = 0;
    tSm_data model = cache_acquire();
    charge = model->bms.batteryPercent;
    cache_release();
    return charge;
}

void batterySm_setBatteryChargeMv(uint16_t mv)
{
    tSm_data model = cache_acquire();
    model->bms.batteryPercent_mv = mv;
    cache_release();
}

uint16_t batterySm_getBatteryChargeMv(void)
{
    uint16_t chargeMv = 0;
    tSm_data model = cache_acquire();
    chargeMv = model->bms.batteryPercent_mv;
    cache_release();
    return chargeMv;
}

void batterySm_setBatteryLow(bool low)
{
    tSm_data model = cache_acquire();
    model->bms.batteryLow = low;
    cache_release();
}

bool batterySm_isBatteryLow(void)
{
    bool low = false;
    tSm_data model = cache_acquire();
    low = model->bms.batteryLow;
    cache_release();
    return low;
}

void dispSm_setCurrentFrame(eDispFrame frame)
{
    tSm_data model = cache_acquire();
    model->dispFrame = frame;
    cache_release();
}

eDispFrame dispSm_getCurrentFrame(void)
{
    eDispFrame frame = E_DISP_FRAME_NONE;
    tSm_data model = cache_acquire();
    frame = model->dispFrame;
    cache_release();
    return frame;
}
