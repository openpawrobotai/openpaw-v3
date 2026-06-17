/**
 ********************************************************************************
 * @file        play_messages.c
 * @ingroup     components
 * @brief       Play messages from the system
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 ********************************************************************************
 */
#include "audio_manager.h"
#include "play_messages.h"
#include "prj_config.h"
#include "model.h"

#define MESSAGE_MAP_STARTUP "/intr/sys/01.mp3" // done
#define MESSAGE_MAP_CONNECT "/intr/sys/02.mp3" // done
#define MESSAGE_MAP_CONNECTED "/intr/sys/03.mp3"
#define MESSAGE_MAP_DISCONNECTED "/intr/sys/11.mp3"      // done
#define MESSAGE_MAP_WIFI_SETUP_FAILED "/intr/sys/12.mp3" // done
#define MESSAGE_MAP_ERROR_PLAYING "/intr/sys/04.mp3"     // done
#define MESSAGE_MAP_ERROR_CONNECTED "/intr/sys/05.mp3"   // done
#define MESSAGE_MAP_RFID_INSERT "/intr/sys/06.mp3"       // done
#define MESSAGE_MAP_RFID_REMOVE "/intr/sys/07.mp3"       // done
#define MESSAGE_MAP_RFID_VOLUMECHANGE "/intr/sys/08.mp3"
#define MESSAGE_MAP_RADIO_SLEEP_ENTRY_CHIME "/intr/sys/09.mp3" // done
#define MESSAGE_MAP_RADIO_SLEEP_EXIT_CHIME "/intr/sys/10.mp3"  // done
#define MESSAGE_MAP_BATTERY_LOW "/intr/sys/13.mp3"             // done
#define MESSAGE_MAP_BATTERY_DEAD "/intr/sys/14.mp3"            // done
#define MESSAGE_MAP_WAKEUP_FROM_SLEEP "/intr/sys/15.mp3"            // done

#define MESSAGE_MAP_CHAPTER "/intr/chp/"

void playMessage_startup(void)
{
    uint8_t vol = audioSm_getVolume();
    audioManager_setVolume(PRJ_CONFIG_AUDIO_MED_VOLUME);
    audioManager_playBlockingFile(MESSAGE_MAP_STARTUP);
    audioManager_setVolume(vol);
}

void playMessage_chapter(uint8_t chapter)
{
    char filename[50] = {0};
    snprintf(filename, 50, "%s%02d.mp3", MESSAGE_MAP_CHAPTER, chapter);
    audioManager_playBlockingFile(filename);
}

void playMessage_connect(void)
{
    uint8_t vol = audioSm_getVolume();
    audioManager_setVolume(PRJ_CONFIG_AUDIO_MED_VOLUME);
    audioManager_playBlockingFile(MESSAGE_MAP_CONNECT);
    audioManager_setVolume(vol);
}

void playMessage_connected(void)
{
    uint8_t vol = audioSm_getVolume();
    audioManager_setVolume(PRJ_CONFIG_AUDIO_MED_VOLUME);
    audioManager_playBlockingFile(MESSAGE_MAP_CONNECTED);
    audioManager_setVolume(vol);
}

void playMessage_disconnected(void)
{
    uint8_t vol = audioSm_getVolume();
    audioManager_setVolume(PRJ_CONFIG_AUDIO_MED_VOLUME);
    audioManager_playBlockingFile(MESSAGE_MAP_DISCONNECTED);
    audioManager_setVolume(vol);
}

void playMessage_errorPlayingAudio(void)
{
    uint8_t vol = audioSm_getVolume();
    audioManager_setVolume(PRJ_CONFIG_AUDIO_MED_VOLUME);
    audioManager_playBlockingFile(MESSAGE_MAP_ERROR_PLAYING);
    audioManager_setVolume(vol);
}

void playMessage_internetNotConnected(void)
{
    uint8_t vol = audioSm_getVolume();
    audioManager_setVolume(PRJ_CONFIG_AUDIO_MED_VOLUME);
    audioManager_playBlockingFile(MESSAGE_MAP_ERROR_CONNECTED);
    audioManager_setVolume(vol);
}

void playMessage_rfidInserted(void)
{
    uint8_t vol = audioSm_getVolume();
    audioManager_setVolume(PRJ_CONFIG_AUDIO_MED_VOLUME);
    audioManager_playBlockingFile(MESSAGE_MAP_RFID_INSERT);
    audioManager_setVolume(vol);
}

void playMessage_rfidRemoved(void)
{
    uint8_t vol = audioSm_getVolume();
    audioManager_setVolume(PRJ_CONFIG_AUDIO_MED_VOLUME);
    audioManager_playBlockingFile(MESSAGE_MAP_RFID_REMOVE);
    audioManager_setVolume(vol);
}

void playMessage_volumeChanged(void)
{
    audioManager_playBlockingFile(MESSAGE_MAP_RFID_VOLUMECHANGE);
}

void playMessage_sleepRadioSoundEntryChime(void)
{
    uint8_t vol = audioSm_getVolume();
    audioManager_setVolume(PRJ_CONFIG_AUDIO_MED_VOLUME);
    audioManager_playBlockingFile(MESSAGE_MAP_RADIO_SLEEP_ENTRY_CHIME);
    audioManager_setVolume(vol);
}

void playMessage_sleepRadioSoundExitChime(void)
{
    uint8_t vol = audioSm_getVolume();
    audioManager_setVolume(PRJ_CONFIG_AUDIO_MED_VOLUME);
    audioManager_playBlockingFile(MESSAGE_MAP_RADIO_SLEEP_EXIT_CHIME);
    audioManager_setVolume(vol);
}

void playMessage_wakeupFromSleep(void)
{
    uint8_t vol = audioSm_getVolume();
    audioManager_setVolume(PRJ_CONFIG_AUDIO_MED_VOLUME);
    audioManager_playBlockingFile(MESSAGE_MAP_WAKEUP_FROM_SLEEP);
    audioManager_setVolume(vol);
}

void playMessage_lowBattery(void)
{
    uint8_t vol = audioSm_getVolume();
    audioManager_setVolume(PRJ_CONFIG_AUDIO_MED_VOLUME);
    audioManager_playBlockingFile(MESSAGE_MAP_BATTERY_DEAD);
    audioManager_setVolume(vol);
}
