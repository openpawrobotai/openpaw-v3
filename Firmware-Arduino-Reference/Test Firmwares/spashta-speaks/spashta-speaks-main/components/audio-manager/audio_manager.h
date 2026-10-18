/**
 ********************************************************************************
 * @file        audio_manager.h
 * @ingroup     components
 * @brief       Audio application for the system
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 ********************************************************************************
 */

#ifndef AUDIO_APP_H
#define AUDIO_APP_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        SET_VOLUME,
        GET_VOLUME,
        PAUSE_PLAY,
        GET_SET_SEEK,
        STOP,
        CONNECTTOHOST,
        CONNECTTOSPEECH,
        PLAY_AND_WAIT,
        CONNECTTOSD,
        CONNECTTOPRIVHOST
    } tAudioCmd;

    struct audioMessage
    {
        tAudioCmd cmd;
        const char *txt;
        uint32_t value;
        uint32_t ret;
    };

    //! @brief Initialise the audio application
    void audioManager_init(void);

    //! @brief Convert text to speech and play out on speaker
    //! @param[in]  text - text to convert to audio
    //! @returns Success or failure of the audio out
    bool audioManager_playSpeech(const char *text);

    //! @brief Play a file from SD card
    //! @param[in]  filename - path to file to be played out
    //! @returns Success or failure of the audio out
    bool audioManager_playFile(const char *filename);

    //! @brief Play a file from SD card and block until playback
    //! @param[in]  filename - path to file to be played out
    //! @returns Success or failure of the audio out
    bool audioManager_playBlockingFile(const char *filename);

    //! @brief Play a file from an online link
    //! @param[in]  host - Online link to be played from
    //! @returns Success or failure of the audio out
    bool audioManager_playStream(const char *host);

    //! @brief Get audio volume
    //! @returns Audio volume
    uint8_t audioManager_getVolume(void);

    //! @brief Get audio volume
    //! @param[in]  vol - Audio volume
    //! @returns success or failure of this API
    bool audioManager_setVolume(uint8_t vol);

    //! @brief Play/Pause audio
    //! @param[in]  pause - true to pause, false to play
    //! @returns success or failure of this API
    bool audioManager_pauseResume(bool pause);

    //! @brief Stop a playing song
    //! @returns success or failure of this API
    bool audioManager_stopSong(void);

    //! @brief Get and set seek into model
    bool audioManager_getSeek(void);

#ifdef __cplusplus
}
#endif

#endif /* AUDIO_APP_H */