/**
 ********************************************************************************
 * @file        main.c
 * @ingroup     main
 * @brief       Starter main file for the application
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 ********************************************************************************
 */
#include <esp_log.h>
#include "system.h"
#include "nvs_flash.h"
#include "mbedtls/platform.h"
#include "esp_heap_caps.h"

void *calloc_psram(size_t n, size_t size) {
    return heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

/* @brief tag used for ESP serial console messages */
static const char TAG[] = "main";

void app_main(void)
{
	mbedtls_platform_set_calloc_free(calloc_psram, free);
	
	ESP_LOGI(TAG, "Starting project");
	esp_err_t ret = nvs_flash_init();

	if (ret == ESP_ERR_NVS_NO_FREE_PAGES)
	{
		ESP_ERROR_CHECK(nvs_flash_erase());
		ret = nvs_flash_init();
	}
	ESP_ERROR_CHECK(ret);
	system_init();

	/* Code should never reach here.. */
}