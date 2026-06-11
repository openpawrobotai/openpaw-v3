/**
 * @file        cache.c
 * @ingroup     components
 * @brief       State model data cache.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 * @{
 */
#include "cache.h"
#include "sm_model.h"
#include "sm_data.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>


//! state model data access semaphore
static SemaphoreHandle_t m_cache_lock = NULL;

//! state model data
static tSm m_cache_data;

//! state model data reference
static tSm* m_cache_dataRef = &m_cache_data;

esp_err_t cache_init( void )
{
    if(m_cache_lock == NULL){

        m_cache_lock = xSemaphoreCreateMutex();

		if(m_cache_lock){
			return ESP_OK;
		}
		else{
			return ESP_FAIL;
		}
    }
	else{
		return ESP_OK;
	}
}

tSm_data cache_acquire( void )
{
    if(m_cache_lock){
		if( xSemaphoreTake( m_cache_lock, portMAX_DELAY ) == pdTRUE ) {
			return m_cache_dataRef;
		}
		else{
			return NULL;
		}
	}
	else{
		return NULL;
	}
    return m_cache_dataRef;
}

void cache_release( void )
{
    xSemaphoreGive( m_cache_lock );
}

