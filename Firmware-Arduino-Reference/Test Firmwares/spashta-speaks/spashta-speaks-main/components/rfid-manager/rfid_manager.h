/**
 * @file        rfid_manager.h
 * @ingroup     components
 * @brief       RFID manager for storage into model.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 * @{
 */
#ifndef RFID_MANAGER_H
#define RFID_MANAGER_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        E_RFID_DETECT_UNKNOWN,
        E_RFID_DETECT_TRUE,
        E_RFID_DETECT_FALSE,
        E_RFID_DETECT_MAX
    } eRfidDetectState;
    
    //! @brief Initialise and start the RFID manager
    void rfidManager_init(void);

#ifdef __cplusplus
}
#endif

#endif /* RFID_MANAGER_H */