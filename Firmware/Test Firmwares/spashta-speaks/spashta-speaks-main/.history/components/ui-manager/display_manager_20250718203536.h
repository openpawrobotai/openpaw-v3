/**
 * @file        display_manager.h
 * @ingroup     components
 * @brief       Display manager.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 * @{
 */
#ifndef DISPLAY_MANAGER_H
#define DISPLAY_MANAGER_H

#include <stdbool.h>
#include "sm_model.h"

#ifdef __cplusplus
extern "C"
{
#endif

    //! @brief Initialise and start the Display manager
    void displayManager_init(void);

    //! @brief Turn on the display
    void displayManager_turnOn(void);

    //! @brief Turn off the display
    void displayManager_turnOff(void);

    //! @brief Show a frame on screen
    //! @param[in] frame - frame ID
    void displayManager_displayFrame(eDispFrame frame);
    // void bms_init(void);

#ifdef __cplusplus
}
#endif

#endif /* DISPLAY_MANAGER_H */
