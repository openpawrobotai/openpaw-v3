/**
 ********************************************************************************
 * @file        wifi_manager.h
 * @ingroup     components
 * @brief       Defines all functions necessary for esp32 to connect to a wifi/scan wifis
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.   
 ********************************************************************************
 */

#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialise WiFi Manager
 */
void wifiManager_init(void);
void cleanup_connection_state(void);
#ifdef __cplusplus
}
#endif

#endif /* WIFI_MANAGER_H */
