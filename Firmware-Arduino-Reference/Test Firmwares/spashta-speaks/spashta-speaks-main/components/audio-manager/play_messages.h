/**
 ********************************************************************************
 * @file        play_messages.h
 * @ingroup     components
 * @brief       Play messages from the system
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 ********************************************************************************
 */

#ifndef PLAY_MESSAGES_H
#define PLAY_MESSAGES_H

#include <stdbool.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C"
{
#endif

    //! @brief Play the startup message
    void playMessage_startup(void);

    //! @brief Play the chapter number
    //! @param[in] chapter chapter number
    void playMessage_chapter(uint8_t chapter);

    //! @brief Play WiFi connecting message
    void playMessage_connect(void);

    //! @brief Play WiFi connected message
    void playMessage_connected(void);

    //! @brief Play WiFi disconnected message
    void playMessage_disconnected(void);

    //! @brief Play error message - error playing audio
    void playMessage_errorPlayingAudio(void);

    //! @brief Play error message - internet not connected
    void playMessage_internetNotConnected(void);

    //! @brief Play message - RFID inserted
    void playMessage_rfidInserted(void);

    //! @brief Play message - RFID inserted
    void playMessage_rfidRemoved(void);

    //! @brief Play volume changed sound
    void playMessage_volumeChanged(void);

    //! @brief Play starting of sleep sounds
    void playMessage_sleepRadioSoundExitChime(void);

    //! @brief Play starting of sleep sounds
    void playMessage_sleepRadioSoundEntryChime(void);

    //! @brief Play message of waking up from sleep
    void playMessage_wakeupFromSleep(void);

    //! @brief Play message for low battery
    void playMessage_lowBattery(void);

#ifdef __cplusplus
}
#endif

#endif /* PLAY_MESSAGES_H */