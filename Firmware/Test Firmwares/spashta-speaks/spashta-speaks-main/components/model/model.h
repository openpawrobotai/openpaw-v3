/**
 * @file        model.h
 * @ingroup     components
 * @brief       State model interface (top level).
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 * @{
 */
#ifndef MODEL_H
#define MODEL_H
#include <stdbool.h>
#include <inttypes.h>
#include "sm_model.h"

#ifdef __cplusplus
extern "C"
{
#endif

    //! @brief Initialise state model
    void model_init(void);

    //! @brief Set WiFi state
    //! @param[in] state - state of the wifi
    void wifiSm_setState(tWiFiStates state);

    //! @brief Get WiFi state
    //! @return state - state of the wifi
    tWiFiStates wifiSm_getState(void);

    //! @brief Write into model that tag is available
    //! @param[in] available - available/not available
    void rfidSm_tagAvailable(bool available);

    //! @brief Write into model that tag is available
    //! @returns Tag available/not available
    bool rfidSm_isTagAvailable(void);

    //! @brief Write into model the tag serial number
    //! @param[in] tag - serial number from tag
    void rfidSm_setCurrentTag(uint64_t tag);

    //! @brief Write into model the tag serial number
    //! @returns get serial number from tag
    uint64_t rfidSm_getCurrentTag(void);

    //! @brief Set if an OTA is available
    //! @param[in] avail - OTA availability true/false
    void otaSm_setAvailable(bool avail);

    //! @brief Get if an OTA is available
    //! @returns OTA available true/false
    bool otaSm_isAvailable(void);

    //! @brief Set if an OTA is running
    //! @param[in] running - OTA running true/false
    void otaSm_setRunning(bool avail);

    //! @brief Get if an OTA is running
    //! @returns OTA running true/false
    bool otaSm_isRunning(void);

    //! @brief Set URL to fetch the OTA from
    //! @param[in] url URL to be set for fetching
    void otaSm_setUrl(char *url, uint16_t len);

    //! @brief Get the url for OTA
    //! @param[in] url - string to put the URL in; note-prior memory allocation
    //! @returns Success/failure of the get action
    bool otaSm_getUrl(char *url);

    //! @brief Get the version of the system
    //! @param[in] version - pointer to the version string
    //! @return success/failure of operation
    bool versionSm_getVersionString(char *version);

    //! @brief Get the device ID of the system
    //! @param[in] deviceId - pointer to the deviceId string
    //! @return success/failure of operation
    bool systemSm_getDeviceId(char *deviceId);

    //! @brief Set the system error
    //! @param[in] err - error in the system
    void systemSm_setSysError(tSystemError err);

    //! @brief Get the system error
    //! @return error in the system
    tSystemError systemSm_getSysError(void);

    //! @brief Increments volume
    void audioSm_volumeInc(void);

    //! @brief Decrements volume
    void audioSm_volumeDecr(void);

    //! @brief Reset chapter number to 1
    void audioSm_resetChapter(void);

    //! @brief Set if we are playing a track
    //! @param[in] playing playing(true)/not playing(false0
    void audioSm_setPlayingTrack(bool playing);

    //! @brief Get if we are playing a track
    //! @returns playing playing(true)/not playing(false0
    bool audioSm_isPlayingTrack(void);

    //! @brief Set signal for playing next
    //! @param[in] playing playing(true)/not playing(false)
    void audioSm_setPlayNext(bool playing);

    //! @brief Get if to play next
    //! @returns playing(true)/not playing(false0
    bool audioSm_toPlayNext(void);

    //! @brief Get current volume
    //! @returns current volume
    uint8_t audioSm_getVolume(void);

    //! @brief Toggle the pause state
    void audioSm_togglePause(void);

    //! @brief Get if audio is paused
    //! @returns paused status
    bool audioSm_isPaused(void);

    //! @brief Set paused state
    //! @param[in] paus - pause status
    void audioSm_setPaused(bool pause);

    //! @brief Get if audio is playing
    //! @returns playing status status
    bool audioSm_isPlaying(void);

    //! @brief Set if audio is playing
    //! @param[in] playing - if the audio is playing true/false
    void audioSm_setPlaying(bool playing);

    //! @brief Set chapter number
    //! @param[in] chap - chapter number to set
    void audioSm_setPlayingChapterNum(uint8_t chap);

    //! @brief Set selected chapter number
    //! @param[in] chap - chapter number to set
    void audioSm_setSelectedChapterNum(uint8_t chap);

    //! @brief Set error for audio
    //! @param[in] err - error status true/false
    void audioSm_setError(bool err);

    //! @brief Get error for audio
    //! @returns error status true/false
    bool audioSm_isError(void);

    //! @brief Increments chapter
    void audioSm_chapterInc(void);

    //! @brief Decrements chapter
    void audioSm_chapterDecr(void);

    //! @brief Get current chapter
    //! @returns current chapter
    uint8_t audioSm_getChapterPlaying(void);

    //! @brief Get selected chapter
    //! @returns selected chapter
    uint8_t audioSm_getChapterSelected(void);

    //! @brief Set MAX number of chapters
    //! @param[in] chap - max number of chapters
    void audioSm_setMaxChapters(uint8_t chap);

    //! @brief Get MAX number of chapters
    //! @returns chap - max number of chapters
    uint8_t audioSm_getMaxChapters(void);

    //! @brief Reset max chapters value for the RFID
    void audioSm_resetMaxChapters(void);

    //! @brief Set seek value for the RFID
    //! @param[in] seek - seek of the song being played
    void audioSm_setSeek(uint32_t seek);

    //! @brief Get seek value for the RFID
    //! @returns seek of the song being played
    uint32_t audioSm_getSeek(void);

    //! @brief Reset seek value for the RFID
    void audioSm_resetSeek(void);

    //! @brief Set last rfid being played
    //! @param[in] rfid - rfid card number being played
    void audioSm_setLastRfid(uint64_t rfid);

    //! @brief Get last rfid being played
    //! @returns rfid card number being played
    uint64_t audioSm_getLastRfid(void);

    //! @brief Reset last playing RFID
    void audioSm_resetLastRfid(void);

    //! @brief Set in resume mode
    //! @param[in] resume - is resuming; true - resuming, false - not resuming
    void audioSm_setResume(bool resuming);

    //! @brief Get if in resume mode
    //! @returns is resuming; true- resuming, false - not resuming
    bool audioSm_isResuming(void);

    //! @brief Set ready to download
    //! @param[in] ready - ready to download; true - ready, false - not ready
    void audioSm_setReadyToDownload(bool ready);

    //! @brief Get if ready to download
    //! @returns ready to download; true - ready, false - not ready
    bool audioSm_isReadyToDownload(void);

    //! @brief Set system scene
    //! @param[in] scene - Scene ID
    void systemSm_setScene(uint8_t scene);

    //! @brief Get system scene
    //! @returns Scene ID
    uint8_t systemSm_getScene(void);

    //! @brief Set right button click
    //! @param[in] click - click state
    void buttonSm_setRightButtonClick(uint8_t click);

    //! @brief Get right button click
    //! @returns click state
    uint8_t buttonSm_getRightButtonClick(void);

    //! @brief Clear right button click
    void buttonSm_clearRightButtonClick(void);

    //! @brief Set left button click
    //! @param[in] click - click state
    void buttonSm_setLeftButtonClick(uint8_t click);

    //! @brief Get left button click
    //! @returns click state
    uint8_t buttonSm_getLeftButtonClick(void);

    //! @brief Clear left button click
    void buttonSm_clearLeftButtonClick(void);

    //! @brief Set Power button click
    //! @param[in] click - click state
    void buttonSm_setPowerButtonClick(uint8_t click);

    //! @brief Get Power button click
    //! @returns click state
    uint8_t buttonSm_getPowerButtonClick(void);

    //! @brief Clear Power button click
    void buttonSm_clearPowerButtonClick(void);

    //! @brief Add time to sleep timer in ms
    //! @param[in] ms - milliseconds to add to that timer
    void systemSm_incSleepTimer(uint16_t ms);

    //! @brief Force device to sleep
    //! @param[in] ms - milliseconds to add to that timer
    void systemSm_forceToSleep(void);

    //! @brief Set charging status
    //! @param[in] state - charging state. true - charging, false - not charging
    void batterySm_setCharging(bool state);

    //! @brief Get charging status
    //! @returns charging state. true - charging, false - not charging
    bool batterySm_isCharging(void);

    //! @brief Set battery charge %
    //! @param[in] charge % charge in the battery
    void batterySm_setBatteryCharge(float charge);

    //! @brief Get battery charge %
    //! @returns charge % charge in the battery
    float batterySm_getBatteryCharge(void);

    //! @brief Set battery charge in millivolt
    //! @param[in] mv - millivolt charge in the battery
    void batterySm_setBatteryChargeMv(uint16_t mv);

    //! @brief Get battery charge in millivolt
    //! @returns charge charge in the battery
    uint16_t batterySm_getBatteryChargeMv(void);

    //! @brief Set model if the battery is low
    //! @param[in] low - if the battery is low
    void batterySm_setBatteryLow(bool low);

    //! @brief Get from model if the battery is low
    //! @returns if the battery is low
    bool batterySm_isBatteryLow(void);

    //! @brief Set model for current display screen
    //! @param[in] frame current frame
    void dispSm_setCurrentFrame(eDispFrame frame);

    //! @brief Get from model current display screen
    //! @returns current frame
    eDispFrame dispSm_getCurrentFrame(void);

#ifdef __cplusplus
}
#endif

#endif /* MODEL_H */
