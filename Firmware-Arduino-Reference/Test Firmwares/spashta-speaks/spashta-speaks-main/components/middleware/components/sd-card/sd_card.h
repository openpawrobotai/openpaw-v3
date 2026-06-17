/**
 ********************************************************************************
 * @file        sd_card.h
 * @ingroup     components
 * @brief       SD card functions, uses SDMMC peripheral to communicate with SD card.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 ********************************************************************************
 */
#ifndef SD_CARD_H
#define SD_CARD_H
#include <stdbool.h>
#include <esp_err.h>

#ifdef __cplusplus
extern "C"
{
#endif

    esp_err_t sd_card_init(void);

    uint8_t sd_card_listDir(const char *dirname, bool print);

    void sd_card_createDir(const char *path);

    void sd_card_removeDir(const char *path);

    void sd_card_readFile(const char *path);

    void sd_card_writeFile(const char *path, const char *message);

    void sd_card_appendFile(const char *path, const char *message);

    void sd_card_renameFile(const char *path1, const char *path2);

    void sd_card_deleteFile(const char *path);

    void sd_card_removeDir_with_files(const char *path);

#ifdef __cplusplus
}
#endif

#endif /* SD_CARD_H */
