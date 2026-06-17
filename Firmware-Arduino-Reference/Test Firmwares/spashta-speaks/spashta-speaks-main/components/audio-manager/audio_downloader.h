/**
 ********************************************************************************
 * @file        audio_downloader.h
 * @ingroup     components
 * @brief       Download audio into SD card
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 ********************************************************************************
 */

#ifndef AUDIO_DOWNLOADER_H
#define AUDIO_DOWNLOADER_H

#include <stdbool.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C"
{
#endif
    typedef enum
    {
        E_DWNL_FOLDER,
        E_DWNL_CHAPTER,
        E_DWNL_INTERNAL_FOLDER,
        E_DWNL_INTR,    // unused atm
    } eDwnlType;

    typedef struct
    {
        eDwnlType type;
        uint64_t rfid;
        uint64_t last_update_ts;
        uint64_t updated_at_ts;
        uint8_t chapter;
        char url[512];
        bool valid;
    } tDwnlObject;

    //! @brief Initialise audio downloading
    void audioDownloader_init(void);

    //! @brief Download a file
    //! @param[in] obj - details of audio to be downloaded
    //! @returns if the download is scheduled
    bool audioDownloader_downloadThis(tDwnlObject obj);

    //! Stop download if downloading
    void audioDownloader_stopDownloading(void);

#ifdef __cplusplus
}
#endif

#endif /* AUDIO_DOWNLOADER_H */
