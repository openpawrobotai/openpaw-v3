/**
 * @file        rfid_manager.c
 * @ingroup     components
 * @brief       RFID manager for storage into model.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 * @{
 */
#include <esp_log.h>
#include <esp_sleep.h>
#include <string.h>
#include "rfid_manager.h"
#include "model.h"
#include "rc522.h"
#include "picc/rc522_mifare.h"
#include "driver/rc522_spi.h"
#include "rc522_picc.h"
#include "prj_config.h"
#include "driver/gpio.h"
#include "iot_button.h"
#include <ctype.h>
#include <WString.h>
#include "logger.h"
#include "esp_http_client.h"

extern esp_http_client_handle_t _httpClient;
static void rfid_stop(void);

#define BUTTON_PIN_BITMASK(GPIO) (1ULL << GPIO) // 2 ^ GPIO_NUMBER in hex

static const char *TAG = "rfid-man";
static rc522_driver_handle_t driver;
static rc522_spi_config_t driver_config = {
    .host_id = SPI2_HOST,
    .bus_config = &(spi_bus_config_t){
        .miso_io_num = PRJ_CONFIG_RFID_MISO,
        .mosi_io_num = PRJ_CONFIG_RFID_MOSI,
        .sclk_io_num = PRJ_CONFIG_RFID_SCK,
    },
    .dev_config = {
        .spics_io_num = PRJ_CONFIG_RFID_SDA,
    },
    .rst_io_num = -1,
};
static rc522_handle_t scanner;
static bool rfid_running = false;

uint64_t byteToUint64(const uint8_t *uidBytes, size_t uidSize)
{
    uint64_t result = 0;

    for (int i = 0; i < uidSize; ++i)
    {
        result = (result << 8) | uidBytes[i];
    }

    return result;
}
#if PRJ_CONFIG_RFID_READ_VALUE_ENABLED == 1
static void rc522_dumpBlock(uint8_t buffer[RC522_MIFARE_BLOCK_SIZE])
{
    for (uint8_t i = 0; i < RC522_MIFARE_BLOCK_SIZE; i++)
    {
        esp_log_write(ESP_LOG_DEBUG, TAG, "%02" RC522_X " ", buffer[i]);
    }

    esp_log_write(ESP_LOG_DEBUG, TAG, "\n");
}

static esp_err_t rc522_readValue(rc522_handle_t scanner, rc522_picc_t *picc, uint16_t *value)
{
    rc522_mifare_key_t key = {
        .type = RC522_MIFARE_KEY_A,
        .value = {PRJ_CONFIG_RFID_KEY},
    };

    if (rc522_mifare_auth(scanner, picc, PRJ_CONFIG_RFID_READ_BLOCK, &key) != ESP_OK)
    {
        ESP_LOGE(TAG, "Auth error");
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t read_buffer[RC522_MIFARE_BLOCK_SIZE] = {0x00};

    ESP_LOGD(TAG, "Reading data from the block %d", PRJ_CONFIG_RFID_READ_BLOCK);
    if (rc522_mifare_read(scanner, picc, PRJ_CONFIG_RFID_READ_BLOCK, read_buffer) != ESP_OK)
    {
        ESP_LOGE(TAG, "Read error");
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGD(TAG, "Current data:");
    rc522_dumpBlock(read_buffer);

    char numStr[6] = {0}; // Max 5 digits + null terminator (65535 is 5 digits)
    uint8_t index = 0;

    // Start parsing after the NDEF header (skip first 7 bytes)
    for (int i = 7; i < RC522_MIFARE_BLOCK_SIZE && index < 5; i++)
    {
        if (read_buffer[i] == 0x00 || read_buffer[i] == 0xFE)
        {
            break; // Stop at null terminator
        }
        if (isdigit(read_buffer[i]))
        {
            numStr[index++] = (char)read_buffer[i]; // Extract only numeric digits
        }
    }

    *value = (uint16_t)atoi(numStr); // Convert extracted string to uint16_t
    ESP_LOGD(TAG, "Extracted value: %u", *value);

    if (rc522_mifare_deauth(scanner, picc) != ESP_OK)
    {
        ESP_LOGW(TAG, "Deauth failed");
    }

    return ESP_OK;
}
#endif

static void rc522_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    rc522_picc_state_changed_event_t *event = (rc522_picc_state_changed_event_t *)event_data;
    rc522_picc_t *picc = event->picc;

    if (picc->state == RC522_PICC_STATE_ACTIVE)
    {
        rc522_picc_print(picc);
        ESP_LOGI(TAG, "Tag UID (sn: %" PRIu64 ")", byteToUint64(picc->uid.value, picc->uid.length));
#if PRJ_CONFIG_RFID_READ_VALUE_ENABLED == 1
        uint16_t cardValue = 0;
        if (rc522_readValue(scanner, picc, &cardValue) == ESP_OK)
        {
            ESP_LOGI(TAG, "Tag value: %u", cardValue);
            cardValue =55;
            // Correct way to extend a uint16_t to uint64_t:
            uint64_t extendedCardValue = (uint64_t)cardValue; // Zero-extends the value

            rfidSm_tagAvailable(true);
            rfidSm_setCurrentTag(extendedCardValue);
        }
        else
        {
            ESP_LOGE(TAG, "Could not read the card");
            logger_putStringLog("Could not read the card");
        }
#else
        uint64_t uid = byteToUint64(picc->uid.value, picc->uid.length);
        rfidSm_tagAvailable(true);
        rfidSm_setCurrentTag(uid);
#endif
    }
    else if (picc->state == RC522_PICC_STATE_IDLE && event->old_state >= RC522_PICC_STATE_ACTIVE)
    {
        if (_httpClient != NULL) {
            esp_http_client_cleanup(_httpClient);
            _httpClient = NULL;
        }
        ESP_LOGI(TAG, "Tag removed!");
        rfidSm_tagAvailable(false);
        rfidSm_setCurrentTag(0);
        rfid_stop();
    }
}

static void rfid_start(void)
{
    if (rfid_running)
    {
        return;
    }
    if (_httpClient != NULL) {
        esp_http_client_cleanup(_httpClient);
        _httpClient = NULL;
    }
    rfidSm_tagAvailable(false);
    rfidSm_setCurrentTag(0);
    // configure to have RFID over SPI
    rc522_spi_create(&driver_config, &driver);
    rc522_driver_install(driver);
    rc522_config_t scanner_config = {
        .driver = driver,
        .poll_interval_ms = 500,
    };

    if (ESP_OK != rc522_create(&scanner_config, &scanner))
    {
        ESP_LOGE(TAG, "RFID creation failed");
        systemSm_setSysError(E_SYS_ERR_RFID_INIT_FAILED);
        LOG_STATUS_JSON("rfidModule", false);
        return;
    }
    rc522_register_events(scanner, RC522_EVENT_PICC_STATE_CHANGED, rc522_handler, NULL);
    if (ESP_OK != rc522_start(scanner))
    {
        ESP_LOGE(TAG, "RFID starting failed");
        systemSm_setSysError(E_SYS_ERR_RFID_INIT_FAILED);
        LOG_STATUS_JSON("rfidModule", false);
        return;
    }
    LOG_STATUS_JSON("rfidModule", true);
    rfid_running = true;
}

static void rfid_stop(void)
{
    if (scanner != NULL)
    {
        rc522_destroy(scanner);
        rfid_running = false;
    }
    if (_httpClient != NULL) {
        esp_http_client_cleanup(_httpClient);
        _httpClient = NULL;
    }
    rfidSm_tagAvailable(false);
    rfidSm_setCurrentTag(0);
}

#if PRJ_CONFIG_HW_VERSION == 3
static void rfid_detect_cb(void *arg, void *data)
{
    button_event_t state = (button_event_t)data;
    if (state == BUTTON_PRESS_DOWN)
    {
        LOG_STATUS_JSON("cardActivationTest", true);
        ESP_LOGI(TAG, "RFID scanning resuming");
        ESP_LOGI(TAG, "tag detected");
        rfid_start();
    }
    else if (state == BUTTON_PRESS_UP)
    {
        ESP_LOGI(TAG, "RFID scanning pausing");
        rfid_stop();
        ESP_LOGI(TAG, "tag detection lost");
    }
}
#endif

void rfidManager_init(void)
{
    ESP_LOGI(TAG, "RFID manager init started");

#if PRJ_CONFIG_DEV_TEST == 1
    ESP_LOGI(TAG, "RFID has been setup correctly");
#endif
#if PRJ_CONFIG_HW_VERSION == 3
    esp_sleep_wakeup_cause_t reason = esp_sleep_get_wakeup_cause();

    if (reason == ESP_SLEEP_WAKEUP_EXT1)
    {
        // let the device settle down
        uint8_t count = 0;
        while (wifiSm_getState() != E_WIFI_STATE_CONNECTED && count < 10)
        {
            vTaskDelay(pdMS_TO_TICKS(500));
            count++;
        }
        ESP_LOGI(TAG, "Starting RFID scan");
        // get the pin that woke it
        uint64_t wakeup_pin = esp_sleep_get_ext1_wakeup_status();
        ESP_LOGI(TAG, "Wakeup pin: %"PRIu64, wakeup_pin);
        if (wakeup_pin == BUTTON_PIN_BITMASK(PRJ_CONFIG_RFID_DETECT))
        {
            ESP_LOGI(TAG, "RFID detect pin triggered the wakeup");
            rfid_start();
        }
        else if (wakeup_pin == BUTTON_PIN_BITMASK(PRJ_CONFIG_LEFT_RE_SW))
        {
            ESP_LOGI(TAG, "Left rotary encoder pin triggered the wakeup");
            rfidSm_tagAvailable(true);
            rfidSm_setCurrentTag(PRJ_CONFIG_RADIO_TAG_ID);
        }
        else
        {
            ESP_LOGI(TAG, "Unknown pin triggered the wakeup: %llu", wakeup_pin);
        }
    }
    else
    {
        // Some other wakeup source triggered the wakeup
        ESP_LOGI(TAG, "RFID scan paused");
    }

    // Setup RFID detection GPIO
    button_config_t btn_cfg = {
        .type = BUTTON_TYPE_GPIO,
        .gpio_button_config = {
            .gpio_num = PRJ_CONFIG_RFID_DETECT,
            .active_level = 0,
        },
    };
    button_handle_t btn = iot_button_create(&btn_cfg);
    if (btn == NULL)
    {
        ESP_LOGE(TAG, "Failed to create button handle");
        LOG_STATUS_JSON("rfidDetectSwitch", false);
    }
    else
    {
        ESP_LOGI(TAG, "Button handle created successfully");
        LOG_STATUS_JSON("rfidDetectSwitch", true);
    }
    LOG_STATUS_JSON("rfidModule", true);

    iot_button_register_cb(btn, BUTTON_PRESS_DOWN, rfid_detect_cb, BUTTON_PRESS_DOWN);
    iot_button_register_cb(btn, BUTTON_PRESS_UP, rfid_detect_cb, (void *)BUTTON_PRESS_UP);
#endif
}