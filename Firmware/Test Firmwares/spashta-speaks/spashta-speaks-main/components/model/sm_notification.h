/**
 * @file        sm_notification.h
 * @ingroup     components
 * @brief       System state model's notification registry.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 */
#ifndef SM_NOTIFICATION_H
#define SM_NOTIFICATION_H
#include <stdbool.h>
#include <inttypes.h>
#include "prj_config.h"
#include "model.h"
#include "esp_event.h"

#ifdef __cplusplus
extern "C"
{
#endif
    //! @brief Initialise Notification processing loop
    void sm_notificationInit(void);

    //! @brief Register callback for an ID
    //! @param[in] id - ID of the SM notification
    //! @param[in] cb - Callback for the change
    void sm_notificationRegister(eSmNotification_types id, esp_event_handler_t cb);

    //! @brief Deregister callback for an ID
    //! @param[in] id - ID of the SM notification
    void sm_notificationDeregister(eSmNotification_types id, esp_event_handler_t cb);

#ifdef __cplusplus
}
#endif

#endif /* SM_MODEL_H */