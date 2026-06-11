/**
 * @file        sm_notification.c
 * @ingroup     components
 * @brief       System state model's notification registry.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 */
#include "sm_notification.h"
#include "internals/cache.h"
#include "sm_model.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "esp_event.h"
#include "esp_log.h"

// SM notification task priority
#define SM_CONFIG_SM_NOTIFICATION_PRIO 8
#define SM_CONFIG_SM_NOTIFICATION_PERIOD 100
#define SM_CONFIG_SLEEP_TIMEOUT_MS ((uint32_t)PRJ_CONFIG_IDLE_TIMEOUT_TO_SLEEP_MIN * 60 * 1000 - PRJ_CONFIG_SLEEP_ADJUST_TIME_MS)

static esp_event_loop_handle_t sm_notifyHandle = NULL;

static void sm_notificationDetectChange(uint8_t id)
{
    uint32_t currentValue = 0U;
    switch (id)
    {
    case SM_NOTIFICATION_OTA_AVAILABLE:
    {
        currentValue = (uint32_t)otaSm_isAvailable();
    }
    break;
    case SM_NOTIFICATION_WIFI_STATE:
    {
        currentValue = (uint32_t)wifiSm_getState();
    }
    break;
    case SM_NOTIFICATION_OTA_RUNNING:
    {
        currentValue = (uint32_t)otaSm_isRunning();
    }
    break;
    case SM_NOTIFICATION_VOLUME:
    {
        currentValue = (uint32_t)audioSm_getVolume();
    }
    break;
    case SM_NOTIFICATION_RIGHT_BUTTON_CLICK:
    {
        currentValue = (uint32_t)buttonSm_getRightButtonClick();
    }
    break;
    case SM_NOTIFICATION_PAUSE_RESUME:
    {
        currentValue = (uint32_t)audioSm_isPaused();
    }
    break;
    case SM_NOTIFICATION_WIFI_SETUP_MODE:
    {
        currentValue = (uint32_t)((buttonSm_getLeftButtonClick() == E_BUTTON_CLICK_MEDIUM) && (buttonSm_getRightButtonClick() == E_BUTTON_CLICK_MEDIUM));
    }
    break;
    case SM_NOTIFICATION_CHAPTER:
    {
        currentValue = (uint32_t)audioSm_getChapterSelected();
    }
    break;
    case SM_NOTIFICATION_PLAY_NEXT:
    {
        currentValue = (uint32_t)audioSm_toPlayNext();
    }
    break;
    case SM_NOTIFICATION_RFID_AVAILABLE:
    {
        currentValue = (uint32_t)rfidSm_isTagAvailable();
    }
    break;
    case SM_NOTIFICATION_LEFT_BUTTON_CLICK:
    {
        currentValue = (uint32_t)buttonSm_getLeftButtonClick();
    }
    break;
    case SM_NOTIFICATION_BATTERY_CHARGING:
    {
        currentValue = (uint32_t)batterySm_isCharging();
    }
    break;
    case SM_NOTIFICATION_BATTERY_LOW:
    {
        currentValue = (uint32_t)batterySm_isBatteryLow();
    }
    break;
    case SM_NOTIFICATION_SYSTEM_ERROR:
    {
        currentValue = (uint32_t)systemSm_getSysError();
    }
    break;
    case SM_NOTIFICATION_SYSTEM_FORCE_SLEEP:
    {
        currentValue = (uint32_t)buttonSm_getPowerButtonClick();
    }
    break;
    default:
    {
        // do nothing
    }
    break;
    }
    bool isChanged = false;
    tSm_data model = cache_acquire();
    if (currentValue != model->registryList[id].oldValue)
    {
        isChanged = true;
        model->registryList[id].oldValue = currentValue;
        model->registryList[id].currentValue = currentValue;

        // sleep management
        model->timeToSleep = 0;
    }
    if ((model->scene != E_SCENE_ID_IDLE))
    {
        model->timeToSleep = 0;
    }
    if (model->timeToSleep >= SM_CONFIG_SLEEP_TIMEOUT_MS && model->scene == E_SCENE_ID_IDLE)
    {
        if(model->bms.charging == false)
        {
            // ignore the above cb function and go to sleep
            isChanged = true;
            id = SM_NOTIFICATION_GO_TO_SLEEP;
        }
        else
        {
            model->timeToSleep = (SM_CONFIG_SLEEP_TIMEOUT_MS -(SM_CONFIG_SLEEP_TIMEOUT_MS/10));
        }
    }
    if (model->forceSleep)
    {
        // ignore the above cb function and go to sleep
        isChanged = true;
        id = SM_NOTIFICATION_GO_TO_SLEEP;
    }
    cache_release();
    if (isChanged)
    {
        esp_event_post(sm_notifyHandle, id, NULL, 0, 10);
    }
}

static void sm_notificationTask(void *args)
{
    while (true)
    {
        for (eSmNotification_types index = 0; index < SM_NOTIFICATION_MAX; index++)
        {
            sm_notificationDetectChange(index);
        }
        vTaskDelay(pdMS_TO_TICKS(SM_CONFIG_SM_NOTIFICATION_PERIOD));
        systemSm_incSleepTimer(SM_CONFIG_SM_NOTIFICATION_PERIOD);
    }
}

void sm_notificationInit(void)
{
    esp_event_loop_args_t event_args = {
        .queue_size = 32,
        .task_name = NULL, // no task will be created
    };

    esp_event_loop_create(&event_args, &sm_notifyHandle);

    xTaskCreatePinnedToCore(
        sm_notificationTask,            /* Function to implement the task */
        "sm-notify",                    /* Name of the task */
        4096,                           /* Stack size in words */
        NULL,                           /* Task input parameter */
        SM_CONFIG_SM_NOTIFICATION_PRIO, /* Priority of the task */
        NULL,                           /* Task handle. */
        1                               /* Core where the task should run */
    );
}

void sm_notificationRegister(eSmNotification_types id, esp_event_handler_t cb)
{
    esp_err_t err = esp_event_handler_register(sm_notifyHandle, id, cb, NULL);
    if (err != ESP_OK)
    {
        ESP_LOGE("sm-notify", "cannot register callback for ID: %d, err=%d", (uint8_t)id, (uint8_t)err);
    }
}

void sm_notificationDeregister(eSmNotification_types id, esp_event_handler_t cb)
{
    esp_event_handler_unregister(sm_notifyHandle, id, cb);
}
