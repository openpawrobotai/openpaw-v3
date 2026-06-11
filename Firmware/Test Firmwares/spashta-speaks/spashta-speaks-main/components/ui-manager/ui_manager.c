/**
 * @file        ui_manager.c
 * @ingroup     components
 * @brief       UI manager for storage into model.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 * @{
 */

#include <esp_log.h>
#include "ui_manager.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_system.h"
#include "rotary_encoder.h"
#include "prj_config.h"
#include "model.h"
#include "display_manager.h"
#include "logger.h"
#include "iot_button.h"
#include "freertos/timers.h"
 #include "esp_http_client.h"
 
static const char *TAG = "ui-man";

static TimerHandle_t chapter_select_timer = NULL;

/* @brief task handle for the re_manager task */
static TaskHandle_t task_rre_manager = NULL;
static TaskHandle_t task_lre_manager = NULL;

extern esp_http_client_handle_t _httpClient;

// Timer callback function to reset chapter selection
static void chapter_select_timer_callback(TimerHandle_t xTimer)
{
    ESP_LOGD(TAG, "Chapter select timer expired. Resetting selected chapter.");
    if (E_SCENE_ID_AUDIO_PLAYER == systemSm_getScene())
    {
        // Reset the selected chapter to the currently playing chapter
        audioSm_setSelectedChapterNum(audioSm_getChapterPlaying());
        // Optionally, update the display to reflect the reset
        displayManager_displayFrame(E_DISP_FRAME_CHAPTER);
    }
}

static void r_re_task(void *pvParameters)
{
    // Right rotary encoder
    rotary_encoder_info_t rinfo = {0};
    if (rotary_encoder_init(&rinfo, PRJ_CONFIG_RIGHT_RE_CLK, PRJ_CONFIG_RIGHT_RE_DT) != ESP_OK)
    {
        ESP_LOGE(TAG, "Error in right rotary knob init");
        systemSm_setSysError(E_SYS_ERR_RIGHT_KNOB_INIT_FAILED);
        return;
    }
    if (rotary_encoder_enable_half_steps(&rinfo, false) != ESP_OK)
    {
        ESP_LOGE(TAG, "Error in right rotary knob init");
        systemSm_setSysError(E_SYS_ERR_RIGHT_KNOB_INIT_FAILED);
        return;
    }

#if PRJ_CONFIG_DEV_TEST == 1
    ESP_LOGI(TAG, "Right rotary encoder setup correctly");
#endif

#if PRJ_CONFIG_RIGHT_RE_FLIP_ENABLE
    ESP_ERROR_CHECK(rotary_encoder_flip_direction(&rinfo));
#endif

    QueueHandle_t r_event_queue = rotary_encoder_create_queue();
    ESP_ERROR_CHECK(rotary_encoder_set_queue(&rinfo, r_event_queue));

    while (1)
    {
        // Wait for incoming events on the event queue.
        rotary_encoder_event_t event = {0};
        if (xQueueReceive(r_event_queue, &event, portMAX_DELAY) == pdTRUE)
        {
            ESP_LOGD(TAG, "Event: position %" PRId32 ", direction %s", event.state.position,
                     event.state.direction ? (event.state.direction == ROTARY_ENCODER_DIRECTION_CLOCKWISE ? "CW" : "CCW") : "NOT_SET");
            // logger_putRightKnobPosition(event.state.position);
            if (event.state.direction == ROTARY_ENCODER_DIRECTION_CLOCKWISE)
            {
                audioSm_volumeInc();
            }
            else if (event.state.direction == ROTARY_ENCODER_DIRECTION_COUNTER_CLOCKWISE)
            {
                audioSm_volumeDecr();
            }
            // Add a delay to debounce/rate-limit the events
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

static void l_re_task(void *pvParameters)
{
    rotary_encoder_info_t linfo = {0};
    if (rotary_encoder_init(&linfo, PRJ_CONFIG_LEFT_RE_CLK, PRJ_CONFIG_LEFT_RE_DT) != ESP_OK)
    {
        ESP_LOGE(TAG, "Error in left rotary knob init");
        systemSm_setSysError(E_SYS_ERR_LEFT_KNOB_INIT_FAILED);
        return;
    }
    if (rotary_encoder_enable_half_steps(&linfo, false) != ESP_OK)
    {
        ESP_LOGE(TAG, "Error in left rotary knob init");
        systemSm_setSysError(E_SYS_ERR_LEFT_KNOB_INIT_FAILED);
        return;
    }

#if PRJ_CONFIG_DEV_TEST == 1
    ESP_LOGI(TAG, " Left rotary encoder setup correctly");
#endif

#if PRJ_CONFIG_LEFT_RE_FLIP_ENABLE
    ESP_ERROR_CHECK(rotary_encoder_flip_direction(&linfo));
#endif

    QueueHandle_t l_event_queue = rotary_encoder_create_queue();
    ESP_ERROR_CHECK(rotary_encoder_set_queue(&linfo, l_event_queue));

    while (1)
    {
        // Wait for incoming events on the event queue.
        rotary_encoder_event_t event = {0};
        if (xQueueReceive(l_event_queue, &event, portMAX_DELAY) == pdTRUE)
        {
            // Start or reset the chapter selection timer on any left encoder rotation
            if (chapter_select_timer != NULL)
            {
                xTimerReset(chapter_select_timer, 0);
            }

            ESP_LOGD(TAG, "Event: position %" PRId32 ", direction %s", event.state.position,
                     event.state.direction ? (event.state.direction == ROTARY_ENCODER_DIRECTION_CLOCKWISE ? "CW" : "CCW") : "NOT_SET");
            // logger_putLeftKnobPosition(event.state.position);
            if (E_SCENE_ID_AUDIO_PLAYER == systemSm_getScene())
            {
                if (event.state.direction == ROTARY_ENCODER_DIRECTION_CLOCKWISE)
                {
                    // chapter ++
                     uint64_t currentTag = rfidSm_getCurrentTag();

                    if (currentTag == PRJ_CONFIG_RADIO_TAG_ID) {
                        audioSm_setMaxChapters(PRJ_CONFIG_RADIO_MAX_CHANNELS);
                    } else if (currentTag == PRJ_CONFIG_SLEEP_SOUND_TAG) {
                       audioSm_setMaxChapters(PRJ_CONFIG_SLEEP_MAX_CHANNELS);
                    } 
                    audioSm_chapterInc();
                    displayManager_displayFrame(E_DISP_FRAME_NEXT_CHAPTER);
                }
                else if (event.state.direction == ROTARY_ENCODER_DIRECTION_COUNTER_CLOCKWISE)
                {
                    if (audioSm_getChapterSelected() != 1)
                    {
                        // chapter --
                        audioSm_chapterDecr();
                        displayManager_displayFrame(E_DISP_FRAME_PREV_CHAPTER);
                    }
                }
            }
            // Add a delay to debounce/rate-limit the events
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

static void rbutton_cb(void *arg, void *data)
{
    buttonSm_setRightButtonClick((button_click_e)data);
    switch ((button_click_e)data)
    {
    // If the right button is clicked while the chapter selection timer is active,
    // stop the timer as the user has interacted in a different way.
    if (chapter_select_timer != NULL && xTimerIsTimerActive(chapter_select_timer)) { xTimerStop(chapter_select_timer, 0); }
    case BUTTON_CLICK_SINGLE:
        ESP_LOGI(TAG, "single click on R_BUTTON");
        break;
    case BUTTON_CLICK_MEDIUM:
        ESP_LOGI(TAG, "medium click on R_BUTTON");
        break;
    case BUTTON_CLICK_LONG:
        ESP_LOGI(TAG, "long click on R_BUTTON");
        break;
    case BUTTON_CLICK_DOUBLE:
        ESP_LOGI(TAG, "double click on R_BUTTON");
        esp_restart();
        break;
    default:
        break;
    }
}

static void lbutton_cb(void *arg, void *data)
{
    buttonSm_setLeftButtonClick((button_click_e)data);
    uint8_t scene = systemSm_getScene();
    switch ((button_click_e)data)
    {
    // If the left button is clicked, stop the chapter selection timer
    if (chapter_select_timer != NULL && xTimerIsTimerActive(chapter_select_timer)) {
        xTimerStop(chapter_select_timer, 0);
    }
    case BUTTON_CLICK_SINGLE:
        ESP_LOGI(TAG, "single click on L_BUTTON");
        if (scene != E_SCENE_ID_SETUP &&
            scene != E_SCENE_ID_AUDIO_PLAYER &&
            scene != E_SCENE_ID_OTA_RUNNING)
        {
            audioSm_setMaxChapters(PRJ_CONFIG_RADIO_MAX_CHANNELS); 
            rfidSm_tagAvailable(true);
            rfidSm_setCurrentTag(PRJ_CONFIG_RADIO_TAG_ID);
            ESP_LOGI(TAG, "Starting online radio");
        }
        else
        {
            if (rfidSm_getCurrentTag() == PRJ_CONFIG_RADIO_TAG_ID && (audioSm_getChapterPlaying() == audioSm_getChapterSelected()))
            {
                if (_httpClient != NULL) {
                    esp_http_client_cleanup(_httpClient);
                    _httpClient = NULL;
                }
                buttonSm_clearLeftButtonClick();
                rfidSm_tagAvailable(false);
                rfidSm_setCurrentTag(0);
                ESP_LOGI(TAG, "Stopping online radio");
            }
        }
        break;
    case BUTTON_CLICK_MEDIUM:
        ESP_LOGI(TAG, "medium click on L_BUTTON");
        if (buttonSm_getRightButtonClick() != BUTTON_CLICK_MEDIUM)
        {
            if (scene != E_SCENE_ID_SETUP &&
                scene != E_SCENE_ID_AUDIO_PLAYER &&
                scene != E_SCENE_ID_OTA_RUNNING)
            {
                audioSm_setMaxChapters(PRJ_CONFIG_SLEEP_MAX_CHANNELS); 
                rfidSm_tagAvailable(true);
                rfidSm_setCurrentTag(PRJ_CONFIG_SLEEP_SOUND_TAG);
                ESP_LOGI(TAG, "Starting sleep sounds");
            }
            else
            {
                if (rfidSm_getCurrentTag() == PRJ_CONFIG_SLEEP_SOUND_TAG)
                {
                    if (_httpClient != NULL) {
                        esp_http_client_cleanup(_httpClient);
                        _httpClient = NULL;
                    }
                    rfidSm_tagAvailable(false);
                    rfidSm_setCurrentTag(0);
                    ESP_LOGI(TAG, "Stopping sleep sounds");
                }
            }
        }
        break;
    case BUTTON_CLICK_LONG:
        ESP_LOGI(TAG, "long click on L_BUTTON");
        break;
    case BUTTON_CLICK_DOUBLE:
        ESP_LOGI(TAG, "double click on L_BUTTON");
        break;
    default:
        break;
    }
}

static void pwrbutton_cb(void *arg, void *data)
{

    buttonSm_setPowerButtonClick((button_click_e)data);
    switch ((button_click_e)data)
    {
    // If the power button is clicked while the chapter selection timer is active,
    // stop the timer as the user has interacted in a different way.
    if (chapter_select_timer != NULL && xTimerIsTimerActive(chapter_select_timer)) {
        xTimerStop(chapter_select_timer, 0);
    }
    case BUTTON_CLICK_SINGLE:
        ESP_LOGI(TAG, "single click on PWR_BUTTON");
        displayManager_displayFrame(E_DISP_FRAME_SYS_INFO);
        break;
    case BUTTON_CLICK_MEDIUM:
        ESP_LOGI(TAG, "medium click on PWR_BUTTON");
        // systemSm_forceToSleep();
        break;
    case BUTTON_CLICK_LONG:
        ESP_LOGI(TAG, "long click on PWR_BUTTON");
        break;
    case BUTTON_CLICK_DOUBLE:
        ESP_LOGI(TAG, "double click on PWR_BUTTON");
        // esp_restart();
        break;
    default:
        break;
    }
}

static void r_button_init()
{
    // Setup right button
    button_config_t btn_cfg = {
        .type = BUTTON_TYPE_GPIO,
        .gpio_button_config = {
            .gpio_num = PRJ_CONFIG_RIGHT_RE_SW,
            .active_level = 0,
        },
        .long_press_time = 2500,
    };
    button_handle_t btn = iot_button_create(&btn_cfg);
    if (btn == NULL)
    {
        ESP_LOGE(TAG, "Error in right button init");
        LOG_STATUS_JSON("rightButton", false);
    }
    else
    {
        ESP_LOGI(TAG, "Right button setup correctly");
        LOG_STATUS_JSON("rightButton", true);
    }

    /* Register callbacks for the buttons */
    iot_button_register_cb(btn, BUTTON_SINGLE_CLICK, rbutton_cb, (void *)BUTTON_CLICK_SINGLE);
    iot_button_register_cb(btn, BUTTON_DOUBLE_CLICK, rbutton_cb, (void *)BUTTON_CLICK_DOUBLE);
    iot_button_register_cb(btn, BUTTON_LONG_PRESS_START, rbutton_cb, (void *)BUTTON_CLICK_MEDIUM);
#if PRJ_CONFIG_DEV_TEST == 1
    ESP_LOGI(TAG, " Right button setup correctly");
#endif
}

static void l_button_init()
{
    button_config_t btn_cfg = {
        .type = BUTTON_TYPE_GPIO,
        .gpio_button_config = {
            .gpio_num = PRJ_CONFIG_LEFT_RE_SW,
            .active_level = 0,
        },
        .long_press_time = 3200,
    };
    button_handle_t btn = iot_button_create(&btn_cfg);
    if (btn == NULL)
    {
        ESP_LOGE(TAG, "Error in left button init");
        LOG_STATUS_JSON("leftButton", false);
    }
    else
    {
        ESP_LOGI(TAG, "Left button setup correctly");
        LOG_STATUS_JSON("leftButton", true);
    }

    /* Register callbacks for the buttons */
    iot_button_register_cb(btn, BUTTON_SINGLE_CLICK, lbutton_cb, (void *)BUTTON_CLICK_SINGLE);
    iot_button_register_cb(btn, BUTTON_DOUBLE_CLICK, lbutton_cb, (void *)BUTTON_CLICK_DOUBLE);
    iot_button_register_cb(btn, BUTTON_LONG_PRESS_START, lbutton_cb, (void *)BUTTON_CLICK_MEDIUM);
#if PRJ_CONFIG_DEV_TEST == 1
    ESP_LOGI(TAG, " Left button setup correctly");
#endif
}

static void pwr_button_init()
{
    /* Initialise button instance */
    button_config_t btn_cfg = {
        .type = BUTTON_TYPE_GPIO,
        .gpio_button_config = {
            .gpio_num = PRJ_CONFIG_PWR_SW,
            .active_level = 0,
        },
        .long_press_time = 500,
    };
    button_handle_t btn = iot_button_create(&btn_cfg);
    if (btn == NULL)
    {
        ESP_LOGE(TAG, "Error in power button init");
        LOG_STATUS_JSON("pwrButton", false);
    }
    else
    {
        ESP_LOGI(TAG, "Power button setup correctly");
        LOG_STATUS_JSON("pwrButton", true);
    }

    /* Register callbacks for the buttons */
    iot_button_register_cb(btn, BUTTON_SINGLE_CLICK, pwrbutton_cb, (void *)BUTTON_CLICK_SINGLE);
    iot_button_register_cb(btn, BUTTON_DOUBLE_CLICK, pwrbutton_cb, (void *)BUTTON_CLICK_DOUBLE);
    iot_button_register_cb(btn, BUTTON_LONG_PRESS_START, pwrbutton_cb, (void *)BUTTON_CLICK_MEDIUM);
#if PRJ_CONFIG_DEV_TEST == 1
    ESP_LOGI(TAG, " Power button setup correctly");
#endif
}

void uiManager_init(void)
{
    displayManager_init();
    // Create the chapter selection timer (initially inactive)
    chapter_select_timer = xTimerCreate("chapterSelectTimer", pdMS_TO_TICKS(3000), pdFALSE, NULL, chapter_select_timer_callback);
    if (chapter_select_timer == NULL) {
        ESP_LOGE(TAG, "Failed to create chapter select timer");
        // systemSm_setSysError(E_SYS_ERR_TIMER_INIT_FAILED);
    }
    // Initialise rotary encoder
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    xTaskCreatePinnedToCore(l_re_task, "l_re_task", 1024, NULL, 5, &task_lre_manager, 0);
    xTaskCreatePinnedToCore(r_re_task, "r_re_task", 1024, NULL, 5, &task_rre_manager, 0);
    LOG_STATUS_JSON("rightKnob", true);
    LOG_STATUS_JSON("leftKnob", true);

    // Initialise the buttons
    r_button_init();
    l_button_init();

    // Init power button
    pwr_button_init();
}