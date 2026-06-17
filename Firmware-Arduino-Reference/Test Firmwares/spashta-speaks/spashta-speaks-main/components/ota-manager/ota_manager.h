/**
 * @file        ota_manager.h
 * @ingroup     components
 * @brief       Manage over the air update (OTA).
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 * @{
 */
#ifndef OTA_MANAGER_H
#define OTA_MANAGER_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

//! @brief Initialise and start the OTA manager
void otaManager_init( void );

#ifdef __cplusplus
}
#endif

#endif /* OTA_MANAGER_H */