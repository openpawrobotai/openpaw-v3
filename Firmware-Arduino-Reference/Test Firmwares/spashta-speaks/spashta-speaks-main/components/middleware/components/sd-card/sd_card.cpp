#include <esp_log.h>
#include "sd_card.h"
#include <Arduino.h>
#include "SD_MMC.h"
#include "FS.h"
#include "prj_config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char TAG[] = "sd-card";

esp_err_t sd_card_init(void)
{
    ESP_LOGI(TAG, "Initializing SD card using SD_MMC...");

    bool fail = true;
    SD_MMC.setPins(PRJ_CONFIG_SDMMC_CLK_PIN, PRJ_CONFIG_SDMMC_CMD_PIN, PRJ_CONFIG_SDMMC_D0_PIN);
    for (uint8_t i = 0; i < 5; i++)
    {
        ESP_LOGI(TAG, "sd card attempt to init %d", i);
        if (SD_MMC.begin("/sdcard", true, false, 1000))  // true = 1-bit mode, omit for 4-bit
        {
            fail = false;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    if (fail)
    {
        ESP_LOGE(TAG, "SD card init failed");
        return ESP_FAIL;
    }

    // print SD card status
    sdcard_type_t cardType = SD_MMC.cardType();
    if (cardType == CARD_NONE)
    {
        ESP_LOGI(TAG, "No SD card attached");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "SD Card Type: ");
    if (cardType == CARD_MMC)
    {
        ESP_LOGI(TAG, "MMC");
    }
    else if (cardType == CARD_SD)
    {
        ESP_LOGI(TAG, "SDSC");
    }
    else if (cardType == CARD_SDHC)
    {
        ESP_LOGI(TAG, "SDHC");
    }
    else
    {
        ESP_LOGI(TAG, "UNKNOWN");
    }

    return ESP_OK;
}

uint8_t sd_card_listDir(const char *dirname, bool print)
{
    uint8_t noOfFiles = 0;
    ESP_LOGD(TAG, "Listing directory: %s\n", dirname);

    File root = SD_MMC.open(dirname);
    if (!root || !root.isDirectory())
    {
        ESP_LOGE(TAG, "Failed to open directory or not a directory");
        return noOfFiles;
    }

    File file = root.openNextFile();
    while (file)
    {
        if (file.isDirectory())
        {
            if (print)
                ESP_LOGI(TAG, "  DIR : %s", file.name());
        }
        else
        {
            noOfFiles++;
            if (print)
            {
                ESP_LOGI(TAG, "  FILE: %s", file.name());
                ESP_LOGI(TAG, "  SIZE: %d", file.size());
            }
        }
        file = root.openNextFile();
    }
    return noOfFiles;
}

void sd_card_createDir(const char *path)
{
    ESP_LOGI(TAG, "Creating Dir: %s", path);
    if (SD_MMC.mkdir(path))
    {
        ESP_LOGI(TAG, "Dir created");
    }
    else
    {
        ESP_LOGI(TAG, "mkdir failed");
    }
}

void sd_card_removeDir(const char *path)
{
    ESP_LOGI(TAG, "Removing Dir: %s", path);
    if (SD_MMC.rmdir(path))
    {
        ESP_LOGI(TAG, "Dir removed");
    }
    else
    {
        ESP_LOGI(TAG, "rmdir failed");
    }
}

void sd_card_readFile(const char *path)
{
    ESP_LOGI(TAG, "Reading file: %s", path);

    File file = SD_MMC.open(path);
    if (!file)
    {
        ESP_LOGI(TAG, "Failed to open file for reading");
        return;
    }

    ESP_LOGI(TAG, "Read from file:");
    while (file.available())
    {
        ESP_LOGI(TAG, "%02X", file.read());
    }
    file.close();
}

void sd_card_writeFile(const char *path, const char *message)
{
    ESP_LOGI(TAG, "Writing file: %s", path);

    File file = SD_MMC.open(path, FILE_WRITE);
    if (!file)
    {
        ESP_LOGI(TAG, "Failed to open file for writing");
        return;
    }

    if (file.print(message))
    {
        ESP_LOGI(TAG, "File written");
    }
    else
    {
        ESP_LOGI(TAG, "Write failed");
    }

    file.close();
}

void sd_card_appendFile(const char *path, const char *message)
{
    ESP_LOGI(TAG, "Appending to file: %s", path);

    File file = SD_MMC.open(path, FILE_APPEND);
    if (!file)
    {
        ESP_LOGI(TAG, "Failed to open file for appending");
        return;
    }

    if (file.print(message))
    {
        ESP_LOGI(TAG, "Message appended");
    }
    else
    {
        ESP_LOGI(TAG, "Append failed");
    }

    file.close();
}

void sd_card_renameFile(const char *path1, const char *path2)
{
    ESP_LOGI(TAG, "Renaming file %s to %s", path1, path2);
    if (SD_MMC.rename(path1, path2))
    {
        ESP_LOGI(TAG, "File renamed");
    }
    else
    {
        ESP_LOGI(TAG, "Rename failed");
    }
}

void sd_card_deleteFile(const char *path)
{
    ESP_LOGI(TAG, "Deleting file: %s", path);
    if (SD_MMC.remove(path))
    {
        ESP_LOGI(TAG, "File deleted");
    }
    else
    {
        ESP_LOGI(TAG, "Delete failed");
    }
}

void sd_card_removeDir_with_files(const char *path) {
    ESP_LOGI(TAG, "Removing directory: %s", path);

    File root = SD_MMC.open(path);
    if (!root || !root.isDirectory()) {
        ESP_LOGW(TAG, "Not a directory or failed to open: %s", path);
        return;
    }

    File file = root.openNextFile();
    while (file) {
        String filePath = String(path) + "/" + file.name();

        if (file.isDirectory()) {
            // Recursively delete subdirectory
            sd_card_removeDir_with_files(filePath.c_str());
            SD_MMC.rmdir(filePath.c_str());
        } else {
            if (SD_MMC.remove(filePath.c_str())) {
                ESP_LOGI(TAG, "Deleted file: %s", filePath.c_str());
            } else {
                ESP_LOGW(TAG, "Failed to delete file: %s", filePath.c_str());
            }
        }

        file = root.openNextFile();
    }

    root.close();

    // Finally remove the now-empty root directory
    if (SD_MMC.rmdir(path)) {
        ESP_LOGI(TAG, "Directory removed: %s", path);
    } else {
        ESP_LOGW(TAG, "Failed to remove directory: %s", path);
    }
}
