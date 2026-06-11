/**
 * @file        logger.h
 * @ingroup     components
 * @brief       Online logging component.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 *
 * @{
 */
#ifndef LOGGER_H
#define LOGGER_H
#include <inttypes.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        E_LOGGER_DATA_NONE,
        E_LOGGER_DATA_RIGHT_KNOB_POS,
        E_LOGGER_DATA_LEFT_KNOB_POS,
        E_LOGGER_DATA_VOLUME,
        E_LOGGER_DATA_NUMBER_OF_ALBUMS_LOCAL,
        E_LOGGER_DOWNLOAD_TRACK_DATA,
        E_LOGGER_DATA_CHARGING_STATE,
        E_LOGGER_DATA_BATTERY_VOLTS,
        E_LOGGER_DATA_STRING_LOG,
        E_LOGGER_DATA_RIGHT_BUTTON_PRESS,
        E_LOGGER_DATA_LEFT_BUTTON_PRESS,
        E_LOGGER_DATA_POWER_BUTTON_PRESS,
        E_LOGGER_DATA_OTA_STATUS,
        E_LOGGER_DATA_ESP_CRASH,
        E_LOGGER_DATA_ERROR_CODE,
        E_LOGGER_DATA_RFID_TAG,
        E_LOGGER_DATA_SONG_NUMBER,
        E_LOGGER_DATA_PERIODIC,
        E_LOGGER_MCU_CRASH,
        E_LOGGER_SLEEP,
        E_LOGGER_WAKEUP,
        E_LOGGER_DATA_MAX,
    } tLoggerDataType;

    //! @brief Logger initialization
    void logger_init(void);

    //! @brief Logger to put string log
    //! @param[in] log - string log for writing on AtomIot
    void logger_putStringLog(const char *log);

    //! @brief Logger to put knob value on AtomIot
    //! @param[in] value - left knob value
    void logger_putLeftKnobPosition(int32_t value);

    //! @brief Logger to put knob value on AtomIot
    //! @param[in] value - right knob value
    void logger_putRightKnobPosition(int32_t value);

    //! @brief Logger to put RFID card value on AtomIot
    //! @param[in] rfid_num - RFID number
    //! @param[in] song_num - Song number
    void logger_putRfid(uint64_t rfid_num, uint8_t song_num);

    //! @brief Logger to put song number value on AtomIot
    //! @param[in] song_num - Song number
    void logger_putSongNumber(uint8_t song_num);

    void logger_putSleepStat();
    //! @brief Logger put downloaded rfid anc chapter
    //! @param[in] rfid_num - RFID number
    //! @param[in] chapter - Chapter number
    void logger_putRfidDownloadState(uint64_t rfid_num, uint8_t chapter);

#ifdef __cplusplus
}
#endif

#endif /* LOGGER_H */
