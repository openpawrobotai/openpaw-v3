/**
 * @file        display_manager.cpp
 * @ingroup     components
 * @brief       Display manager.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 */
#include "display_manager.h"
#include "prj_config.h"
#include <Wire.h>
#include <esp_log.h>
#include <display_gfx.h>
#include "driver/gpio.h"
#include <display_IS31FL3733.h>
#include "model.h" // Assuming this provides systemSm_getScene()
#include "sm_notification.h" // Assuming this provides state machine access like wifiSm_getState(), audioSm_isPlayingTrack(), etc.
#include "battery.h" // Assuming this provides batterySm_isCharging(), batterySm_getBatteryCharge(), etc.
#include "icons.h" // Assuming icons like _20, _45, _46, etc., are defined here
#include <inttypes.h> // Required for PRIu32 macro
#include "esp_wifi.h" // Required for WIFI_EVENT
#include "esp_event.h" // Required for esp_event_handler_register
#include "freertos/FreeRTOS.h"
#include "freertos/timers.h" // Required for FreeRTOS timers

#define DISP_QUEUE_SIZE 10
#define BATTERY_LOW_DEBOUNCE_CNT 10

// Protects I2C interface usage
static SemaphoreHandle_t i2cMutex;

static TwoWire interface = TwoWire(0);
static Display_IS31FL3733 l_ledmatrix = Display_IS31FL3733();
static Display_IS31FL3733 r_ledmatrix = Display_IS31FL3733();
static bool sysinfoActive = false;
portMUX_TYPE timerMux = portMUX_INITIALIZER_UNLOCKED; // protecting the timer
static TimerHandle_t displayTimer = NULL; // Timer for animations/scheduled clears

static QueueHandle_t _dispQ = NULL;

static const char *TAG = "disp-man";
static battery_MAX17048 bms;
static bool bms_avail = false;
// static bool batteryLevelShown = false; // This variable was unused and has been removed.

// Variable to track the display state that is currently active or being animated by a timer.
static eDispFrame s_current_active_display_state = E_DISP_FRAME_NONE;

// Timer for debouncing WiFi disconnected events
static TimerHandle_t wifi_disconnected_debounce_timer = NULL;


// Forward declarations for internal display functions and timer callbacks
static void safeChangeTimerPeriod(uint32_t ms);
static void safeDeleteTimer(void);
static void disp_render_image(uint16_t image[8][16]);

static void screenClearTimerCallback(TimerHandle_t xTimer);
static void clearDisplay(uint8_t secs);
static void disp_clearFullScheduled(uint8_t secs);
static void disp_clearFull(void);

static void wifiConnCb(TimerHandle_t xTimer);
static void wifiConnDisplay(void);
static void batteryChargeCb(TimerHandle_t xTimer);
static void showBatteryCharging(void);
#if PRJ_CONFIG_SHOW_AUDIO_PLAYBACK == 1
static void audioPlaybackCb(TimerHandle_t xTimer);
static void disp_showAudioPlaybackScreen(void);
#endif
static void battLowCb(TimerHandle_t xTimer);
static void disp_showLowBatteryScreen(void);
static void sysInfoCb(TimerHandle_t xTimer);
static void disp_showSysInfo(void);
static void idleBlinkCb(TimerHandle_t xTimer);
static void disp_showIdleScreen(void);

// Helper function to check if a given display state is controlled by a continuous timer animation.
static bool is_timer_controlled_state(eDispFrame state) {
    // These states start a timer that runs a continuous animation or sequence.
    return (state == E_DISP_FRAME_AUDIO_PLAYER) ||
           (state == E_DISP_FRAME_CHARGING) ||
           (state == E_DISP_FRAME_LOW_BATTERY) ||
           (state == E_DISP_FRAME_SYS_INFO) ||
           (state == E_DISP_FRAME_WIFI) || // WIFI state *can* start a timer (connecting)
           (state == E_DISP_FRAME_IDLE_SCREEN);
}

// The main function that handles transitions between display states
static void disp_showFrame(eDispFrame frame);

static void batteryChargingCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
static void pauseResumeCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
static void volumeChangedCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
static void rfidChangedCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
static void wifiStateChangedCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data); // New WiFi event handler

// New timer callback for WiFi disconnected debounce
static void wifiDisconnectedTimerCb(TimerHandle_t xTimer);


static uint16_t (*bkarray[30])[8][16] = {
    &_55, &_56, &_57, &_58, &_59, &_60, &_61, &_62, &_63, &_64,
    &_65, &_66, &_67, &_68, &_69, &_70, &_71, &_72, &_73, &_74,
    &_75, &_76, &_77, &_78, &_79, &_80, &_81, &_82, &_83, &_84};

static uint16_t (*fwarray[30])[8][16] = {
    &_85, &_86, &_87, &_88, &_89, &_90, &_91, &_92, &_93, &_94,
    &_95, &_96, &_97, &_98, &_99, &_100, &_101, &_102, &_103, &_104,
    &_105, &_106, &_107, &_108, &_109, &_110, &_111, &_112, &_113, &_114};

static uint16_t (*charray[20])[8][16] = {&_1CH, &_2CH, &_3CH, &_4CH, &_5CH, &_6CH, &_7CH, &_8CH, &_9CH, &_10CH, &_11CH, &_12CH, &_13CH, &_14CH, &_15CH, &_16CH, &_17CH, &_18CH, &_19CH, &_20CH};
static uint16_t (*wifiConFrames[4])[8][16] = {&_wifilow, &_wifilow1, &_wifimid1, &_wififull};
static uint16_t (*radioFrames[2])[8][16] = {&_18, &_19};
static uint16_t (*sleeparray[3])[8][16] = {&_15, &_16, &_17};
#if PRJ_CONFIG_SHOW_AUDIO_PLAYBACK == 1
static uint16_t (*apFrame[15])[8][16] = {&_8, &_9, &_6, &_10, &_11, NULL, &_40, &_42, &_41, &_40, &_42, &_41, &_40, &_42, &_41};
static uint16_t (*rpFrame[15])[8][16] = {
    &_6,
    &_4,
    &_5,
    &_13,
    &_14,
    NULL,
    &_40, &_42, &_41, &_40, &_42, &_41, &_40, &_42, &_41};
static uint16_t (*spFrame[15])[8][16] = {&_6, &_8, &_9, &_7, &_4, NULL, &_40, &_42, &_41, &_40, &_42, &_41, &_40, &_42, &_41};
#endif
static uint16_t (*volumeFrames[8])[8][16] = {
    &_47, &_48, &_49, &_50, &_51, &_52, &_53, &_54};

// Battery frame images from _30 to _39 (used for static battery level)
static uint16_t (*batteryFrames[10])[8][16] = {
    &_30, &_31, &_32, &_33, &_34, &_35, &_36, &_37, &_38, &_39};

static uint8_t frameCounter = 0; // Used by various timer callbacks

#if PRJ_CONFIG_HW_VERSION == 3
static void bms_adcInit(void)
{
    analogReadResolution(12);
    analogSetPinAttenuation(GPIO_NUM_8,ADC_11db);
}

static uint32_t bms_readAdcVoltage(void)
{
    return analogReadMilliVolts(PRJ_CONFIG_BATTERY_VOLTAGE_PIN);
}
#endif

// NEW FUNCTION START: batterySm_areActionsAllowed
// This function determines if general user actions (like button presses) are allowed.
// Actions are disabled if the battery charge is below PRJ_CONFIG_BATTERY_ACTION_DISABLED_THRESHOLD (15%).
bool batterySm_areActionsAllowed(void)
{
    float current_charge = batterySm_getBatteryCharge();
    // Actions are allowed only if battery is at or above the action disabled threshold.
    if (current_charge >= PRJ_CONFIG_BATTERY_ACTION_DISABLED_THRESHOLD) {
        return true;
    } else {
        return false;
    }
}
// NEW FUNCTION END: batterySm_areActionsAllowed

bool batterySm_isStreamingAllowed(void)
{
    float current_charge = batterySm_getBatteryCharge();
    bool is_charging = batterySm_isCharging();

    // The non-charging streaming threshold (25.0f) conceptually aligns with GHOST_MODE_MAX_PERCENT.
    // If you prefer to define this in prj_config.h for consistency, do so and reference it.
    const float NON_CHARGING_STREAMING_THRESHOLD = 25.0f;

    // First, check if actions are allowed at all. If not, streaming is also not allowed.
    if (!batterySm_areActionsAllowed()) {
        return false;
    }

    // Streaming is allowed if:
    // 1. Device is charging AND battery charge is strictly above PRJ_CONFIG_BATTERY_CHARGE_STREAMING_THRESHOLD (15%), OR
    // 2. Device is NOT charging AND battery charge is strictly above NON_CHARGING_STREAMING_THRESHOLD (25%).
    if ((is_charging && current_charge > PRJ_CONFIG_BATTERY_CHARGE_STREAMING_THRESHOLD) ||
        (!is_charging && current_charge > NON_CHARGING_STREAMING_THRESHOLD)) {
        return true;
    } else {
        return false;
    }
}
// UPDATED FUNCTION END: batterySm_isStreamingAllowed

static void bms_init(void)
{
    ESP_LOGI(TAG, "BMS starting...");
    xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
    interface.begin(PRJ_CONFIG_DISPLAY_SDA_PIN, PRJ_CONFIG_DISPLAY_SCL_PIN);
    for (uint8_t retry = 0; retry < 7; retry++)
    {
        if (bms.begin(&interface))
        {
            bms_avail = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
    if (bms_avail == true)
    {
        ESP_LOGI(TAG, "BMS is found, continuing...");
        bms.enableSleep(false);
        bms.reset();
        // {
        //     bms.wake();
        // }
        // else
        // {
        //     ESP_LOGE(TAG, "BMS not found, aborting");
        //     systemSm_setSysError(E_SYS_ERR_BMS_INIT_FAILED);
        // }

        ESP_LOGD(TAG, "Reset voltage = %f V", bms.getResetVoltage());
#if PRJ_CONFIG_HW_VERSION == 3
        bms_adcInit();
 // Configure BMS settings for maximum performance
    // bms.enableSleep(false);  // Disable sleep mode for higher performance

    bms.setResetVoltage(3.0f);  // Set reset voltage (adjust based on your battery specs)
    
    // Set charge rate (e.g., 1C to 3C)
    // bms.setChargeRate(2);
    
    // Set discharge rate (e.g., 1C to 3C)
    // bms.setDischargeRate(3);
    
    // Set hibernation threshold (lower values allow higher discharge rates)
    bms.setHibernationThreshold(0.0f);
    
    // Set activity threshold (lower values allow higher discharge rates)
    bms.setActivityThreshold(0.0f);
    
    // Set voltage alerts (adjust based on your battery specs)
    // bms.setAlertVoltages(2.5f, 4.2f);  // Example: 2.5 V to 4.2 V
    
    ESP_LOGI(TAG, "BMS initialized with maximum performance settings");


#endif
    }
    else
    {
        ESP_LOGE(TAG, "BMS not found, aborting");
        systemSm_setSysError(E_SYS_ERR_BMS_INIT_FAILED);
    }
    xSemaphoreGive(i2cMutex);
}
static void bms_getData(void)
{
    static uint8_t batteryLowAlert = 0;

    float cellPercent = 0.0f;
    float cellVoltage = 0.0f;

if (xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        float percent_sum = 0;
        float voltage_sum = 0;
        int valid_readings = 0;
        
        for (int i = 0; i < 100; i++) {
            // Read values with error checking
            float current_percent = bms.cellPercent();
            float current_voltage = bms.cellVoltage();
            
            // Validate readings (adjust thresholds as needed)
            if (current_percent > 0 && current_percent <= 100 && 
                current_voltage > 2.0 && current_voltage < 4.5) {
                percent_sum += current_percent;
                voltage_sum += current_voltage;
                valid_readings++;
            }
            
            // Small delay between readings
            // vTaskDelay(pdMS_TO_TICKS(20));
        }
        
        xSemaphoreGive(i2cMutex);
        
        if (valid_readings > 0) {
            cellPercent = percent_sum / valid_readings;
            cellVoltage = voltage_sum / valid_readings;
        } else {
            ESP_LOGE(TAG, "All BMS readings were invalid");
        }
    }
    else {
            ESP_LOGE(TAG, "Failed to take i2cMutex in bms_getData");
        }
    static uint8_t check_count =0;
    if(cellPercent >0 && cellVoltage >0)
    {
        check_count++;
    batterySm_setBatteryCharge(cellPercent);
    batterySm_setBatteryChargeMv(cellVoltage * 1000);
    }
    if(check_count>3)
    {
        bms_init();
        check_count =0;
    }
    ESP_LOGI(TAG, "Battery voltage: %f V", cellVoltage);
    ESP_LOGI(TAG, "Battery charge: %f percent", cellPercent);
    ESP_LOGI(TAG, "Battery (Dis)charge rate %f percent/hour", bms.chargeRate());
    if (batterySm_getBatteryCharge() <= PRJ_CONFIG_BATTERY_LOW_THRESHOLD)
    {
        batteryLowAlert++;
    }
    else
    {
        batteryLowAlert =0;
    }
    if (batteryLowAlert > 0 && batterySm_isCharging())
    {
        batterySm_setBatteryLow(false);
        batteryLowAlert = 0;
    }
    if (batteryLowAlert >= BATTERY_LOW_DEBOUNCE_CNT)
    {
        batterySm_setBatteryLow(true);
    }
#if PRJ_CONFIG_HW_VERSION == 3
    uint32_t volts = bms_readAdcVoltage();
    ESP_LOGI(TAG, "ADC voltage reading: %" PRIu32 "mV", volts);
#endif
}

static void safeChangeTimerPeriod(uint32_t ms)
{
    TimerHandle_t localTimer;
    portENTER_CRITICAL(&timerMux);
    localTimer = displayTimer;
    portEXIT_CRITICAL(&timerMux);

    if (localTimer != NULL)
    {
        xTimerChangePeriod(localTimer, pdMS_TO_TICKS(ms), 0);
    }
}

static void safeDeleteTimer(void)
{
    TimerHandle_t localTimer;
    portENTER_CRITICAL(&timerMux);
    localTimer = displayTimer;
    displayTimer = NULL; // Set global handle to NULL *before* deleting
    portEXIT_CRITICAL(&timerMux);

    if (localTimer != NULL)
    {
        if (xTimerIsTimerActive(localTimer) == pdTRUE)
        {
            xTimerStop(localTimer, 0);
        }
        xTimerDelete(localTimer, 0);
        ESP_LOGD(TAG, "Display timer deleted.");
    }
    else
    {
        ESP_LOGD(TAG, "safeDeleteTimer called, but displayTimer was already NULL.");
    }
}

static void screenClearTimerCallback(TimerHandle_t xTimer)
{
    ESP_LOGD(TAG, "Screen clear timer triggered.");
    xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
    l_ledmatrix.clear();
    r_ledmatrix.clear();
    l_ledmatrix.display();
    r_ledmatrix.display();
    xSemaphoreGive(i2cMutex);
    dispSm_setCurrentFrame(E_DISP_FRAME_NONE);
    s_current_active_display_state = E_DISP_FRAME_NONE; // Update active state tracker
}

static void clearDisplay(uint8_t secs)
{
    safeDeleteTimer(); // Stop any existing timer
    TimerHandle_t localTimer = xTimerCreate("dispClear", pdMS_TO_TICKS(secs * 1000), pdFALSE, NULL, screenClearTimerCallback);
    portENTER_CRITICAL(&timerMux);
    displayTimer = localTimer; // Set the global handle
    portEXIT_CRITICAL(&timerMux);
    if (localTimer != NULL)
    {
        xTimerStart(localTimer, 0);
        ESP_LOGD(TAG, "Clear display scheduled in %u seconds.", secs);
    }
    else
    {
        ESP_LOGE(TAG, "Failed to create dispClear timer.");
    }
}

static void disp_clearFullScheduled(uint8_t secs)
{
    clearDisplay(secs);
}

static void disp_clearFull(void)
{
    safeDeleteTimer();
    portENTER_CRITICAL(&timerMux);
    frameCounter = 0; // Reset global frame counter
    portEXIT_CRITICAL(&timerMux);
    xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
    r_ledmatrix.clear();
    l_ledmatrix.clear();
    r_ledmatrix.display();
    l_ledmatrix.display();
    xSemaphoreGive(i2cMutex);
    s_current_active_display_state = E_DISP_FRAME_NONE; // Update the active display state when explicitly cleared
    ESP_LOGD(TAG, "Display cleared fully.");
}

static void disp_render_image(uint16_t image[8][16])
{
    xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
    for (uint8_t x = 0; x < 8; x++)
    {
        for (uint8_t y = 0; y < 16; y++)
        {
            if (y < 8)
            {
                l_ledmatrix.drawPixel(y, x, image[x][y]);
            }
            else
            {
                r_ledmatrix.drawPixel(y - 8, x, image[x][y]);
            }
        }
    }
    l_ledmatrix.display();
    r_ledmatrix.display();
    xSemaphoreGive(i2cMutex);
}

static void wifiConnCb(TimerHandle_t xTimer)
{
    portENTER_CRITICAL(&timerMux);
    uint8_t currentFrameIndex = frameCounter;
    portEXIT_CRITICAL(&timerMux);

    if (currentFrameIndex < 4) { // Ensure index is within bounds
        disp_render_image(*wifiConFrames[currentFrameIndex]);
    }
    else
    {
        ESP_LOGE(TAG, "wifiConnCb frameCounter out of bounds: %u", currentFrameIndex);
        portENTER_CRITICAL(&timerMux);
        frameCounter = 0;
        portEXIT_CRITICAL(&timerMux);
        if (frameCounter < 4)
        {
            disp_render_image(*wifiConFrames[frameCounter]);
        }
        else
        {
            xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
            l_ledmatrix.clear(); r_ledmatrix.clear();
            l_ledmatrix.display(); r_ledmatrix.display();
            xSemaphoreGive(i2cMutex);
        }
    }

    portENTER_CRITICAL(&timerMux);
    frameCounter++;
    if (frameCounter == 4)
    {
        frameCounter = 0;
    }
    portEXIT_CRITICAL(&timerMux);
}

static void wifiConnDisplay(void)
{
    safeDeleteTimer(); // Stop any previous timer
    portENTER_CRITICAL(&timerMux);
    frameCounter = 0; // Reset frame counter for this animation
    displayTimer = xTimerCreate("wifiConn", pdMS_TO_TICKS(800), pdTRUE, NULL, wifiConnCb);
    portEXIT_CRITICAL(&timerMux);

    if (displayTimer != NULL)
    {
        xTimerStart(displayTimer, 0);
        ESP_LOGD(TAG, "WiFi connecting animation started.");
    }
    else
    {
        ESP_LOGE(TAG, "Failed to create wifiConn timer.");
    }
}

static void batteryChargeCb(TimerHandle_t xTimer)
{
    portENTER_CRITICAL(&timerMux);
    // Get currentFrameCounter (0 or 1 for blinking)
    uint8_t currentFrameCounter = frameCounter;
    portEXIT_CRITICAL(&timerMux);

    // Check if charging has stopped (added check here as well for robustness)
    if (!batterySm_isCharging())
    {
        safeDeleteTimer();
        s_current_active_display_state = E_DISP_FRAME_NONE;
        portENTER_CRITICAL(&timerMux);
        frameCounter = 0; // Reset for next time
        portEXIT_CRITICAL(&timerMux);
        ESP_LOGD(TAG, "Battery charging animation stopped.");
        xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
        l_ledmatrix.clear();
        r_ledmatrix.clear();
        l_ledmatrix.display();
        r_ledmatrix.display();
        xSemaphoreGive(i2cMutex);
        return;
    }

    float batteryPercent = batterySm_getBatteryCharge(); // Assume 0.0 to 100.0
    if (batteryPercent < 0.0f) batteryPercent = 0.0f;
    if (batteryPercent > 100.0f) batteryPercent = 100.0f;

    // Assuming 10 segments for 0-100%, mapping to indices 0-9.
    // Calculate filled segments (0-9 for partial, 10 for full bar).
    // Integer division gives us the number of 10% blocks.
    uint8_t filledSegments = (uint8_t)(batteryPercent / 10);
    // Handle cases near 100% to ensure the full bar is shown.
    if (batteryPercent >= 95.0f) filledSegments = 10; // Show full bar at 95%+ or above
    // Ensure filledSegments is maximum 10.
    if (filledSegments > 10) filledSegments = 10;


    uint16_t frameImage[8][16];
    memcpy(frameImage, *_20, sizeof(frameImage)); // Use _20 as base (empty battery with plug)

    // Determine the color for filled/blinking segments based on battery percentage
    uint16_t segment_color;
    if (batteryPercent < PRJ_CONFIG_BATTERY_LOW_DISP_THRESHOLD)
    {
        segment_color = 0xF800; // Red
    }
    else if (batteryPercent < 50.0f)
    {
        segment_color = 0xFF83; // Orange/Yellow
    }
    else if (batteryPercent > 95.0f)
    {
        segment_color = 0x07E0; // Green
    }
    else
    {
        segment_color = 0x0BCC; // Teal
    }

    // Segment dimensions and position (derived from _20 image analysis, assuming 10 segments fit from col 3 to col 12)
    uint8_t segment_rows_start = 2; // Start row of the battery level bar
    uint8_t segment_rows_end = 5;   // End row of the battery level bar
    uint8_t segment_start_col = 3;  // Start column of the first segment
    uint8_t segment_width = 1;      // Each segment is 1 column wide
    uint8_t gap_width = 0;          // Assuming no gap between segments in _20 image
    uint8_t num_segments_in_bar = 10; // Total segments available in the bar (assuming columns 3 to 12)

    // 1. Draw the solid filled segments (indices 0 to filledSegments-1)
    for (uint8_t i = 0; i < filledSegments; ++i)
    {
        uint8_t col_start = segment_start_col + i * (segment_width + gap_width);
        // Draw pixels for the current segment
        for (uint8_t row = segment_rows_start; row <= segment_rows_end; ++row)
        {
            for (uint8_t col = col_start; col < col_start + segment_width; ++col)
            {
                // Ensure we don't draw outside the bar area defined by _20 (columns 3 to 12)
                if (col >= segment_start_col && col < segment_start_col + num_segments_in_bar * segment_width)
                {
                    frameImage[row][col] = segment_color;
                }
            }
        }
    }

    // 2. Handle the blinking segment (the next segment to be filled)
    // Only blink if the battery is not yet full (less than 10 segments filled)
    if (filledSegments < num_segments_in_bar)
    {
        // The segment to blink is the first empty one, which is at index 'filledSegments'.
        uint8_t segment_to_blink_index = filledSegments;

        // Determine blink state: ON if currentFrameCounter is 0, OFF if it's 1.
        bool should_blink_on = (currentFrameCounter % 2) == 0;

        if (should_blink_on)
        {
            // Calculate the starting column for the blinking segment
            uint8_t col_start_blink = segment_start_col + segment_to_blink_index * (segment_width + gap_width);

            // Draw the blinking segment if its column is within the valid range for the bar
            if (col_start_blink >= segment_start_col && col_start_blink < segment_start_col + num_segments_in_bar * segment_width)
            {
                for (uint8_t row = segment_rows_start; row <= segment_rows_end; ++row)
                {
                    for (uint8_t col = col_start_blink; col < col_start_blink + segment_width; ++col)
                    {
                        // Double-check bounds while drawing pixels
                        if (col >= segment_start_col && col < segment_start_col + num_segments_in_bar * segment_width)
                        {
                            frameImage[row][col] = segment_color; // Use the determined color
                        }
                    }
                }
            }
            else
            {
                // This should not happen if segment_to_blink_index is calculated correctly and num_segments_in_bar is correct,
                // but it's a safety log.
                ESP_LOGE(TAG, "batteryChargeCb: Calculated blinking segment column out of expected bar bounds: %u (index: %u)", col_start_blink, segment_to_blink_index);
            }
        }
        // Else (should_blink_on is false): the blinking segment is left with the 'empty' representation from the base frame copy (_20).
    }

    // Render the final frame image (solid bars + blinking segment if ON)
    disp_render_image(frameImage);

    // Increment frameCounter and wrap at 2 (for values 0 and 1).
    // This causes the blink period to be 2 * timer_period (e.g., 2 * 1000ms = 2 seconds per blink cycle).
    portENTER_CRITICAL(&timerMux);
    frameCounter++;
    if (frameCounter >= 2)
    {
        frameCounter = 0;
        // ESP_LOGD(TAG, "batteryChargeCb: Blinking cycle complete, resetting frameCounter."); // Optional: uncomment for detailed logs
    }
    portEXIT_CRITICAL(&timerMux);

    // The timer period is set when the timer is created in showBatteryCharging (currently 1000ms).
    // We keep this period constant for a consistent blink rate.
}


static void showBatteryCharging(void)
{
    safeDeleteTimer(); // Stop any previous timer
    portENTER_CRITICAL(&timerMux);
    frameCounter = 0; // Reset frame counter for this animation
    displayTimer = xTimerCreate("batteryCharging", pdMS_TO_TICKS(1000), pdTRUE, NULL, batteryChargeCb); // 1 second period
    portEXIT_CRITICAL(&timerMux);

    if (displayTimer != NULL)
    {
        xTimerStart(displayTimer, 0);
        ESP_LOGD(TAG, "Battery charging animation started.");
    }
    else
    {
        ESP_LOGE(TAG, "Failed to create batteryCharging timer.");
    }
}

#if PRJ_CONFIG_SHOW_AUDIO_PLAYBACK == 1
static void audioPlaybackCb(TimerHandle_t xTimer)
{
    portENTER_CRITICAL(&timerMux);
    uint8_t currentFrameCounter = frameCounter;
    portEXIT_CRITICAL(&timerMux);

    static uint64_t currentTag = 0;
    static uint8_t chp = 0;
    uint8_t totalFrames = 0;
    uint32_t timerPeriod = 1000; // Default timer period


    if (!audioSm_isPlayingTrack() && !audioSm_isPaused())
    {
        safeDeleteTimer();
        s_current_active_display_state = E_DISP_FRAME_NONE;
        portENTER_CRITICAL(&timerMux);
        frameCounter = 0;
        portEXIT_CRITICAL(&timerMux);
        ESP_LOGD(TAG, "Audio playback animation stopped (audio not active).");
        xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
        l_ledmatrix.clear();
        r_ledmatrix.clear();
        l_ledmatrix.display();
        r_ledmatrix.display();
        xSemaphoreGive(i2cMutex);
        return;
    }

    if (currentFrameCounter == 0)
    {
        currentTag = rfidSm_getCurrentTag();
        chp = audioSm_getChapterPlaying();
        ESP_LOGD(TAG, "AudioPlaybackCb: Starting sequence for Tag %llu, Chapter %u", currentTag, chp);
    }

    uint16_t (*frameArray[15])[8][16];
    if (currentTag == PRJ_CONFIG_RADIO_TAG_ID)
    {
        memcpy(frameArray, rpFrame, sizeof(rpFrame));
        totalFrames = sizeof(rpFrame) / sizeof(rpFrame[0]);
    }
    else if (currentTag == PRJ_CONFIG_SLEEP_SOUND_TAG)
    {
        memcpy(frameArray, spFrame, sizeof(spFrame));
        totalFrames = sizeof(spFrame) / sizeof(spFrame[0]);
    }
    else
    {
        memcpy(frameArray, apFrame, sizeof(apFrame));
        totalFrames = sizeof(apFrame) / sizeof(apFrame[0]);
    }


    uint16_t (*frameToRender)[8][16] = NULL;

    if (currentFrameCounter == 0)
    {
        if (currentTag == PRJ_CONFIG_RADIO_TAG_ID)
        {
            if (chp > 0 && chp <= (sizeof(radioFrames) / sizeof(radioFrames[0])) && radioFrames[chp - 1] != NULL)
            {
                frameToRender = radioFrames[chp - 1];
                ESP_LOGD(TAG, "Showing frame for radio chapter %d", chp);
            }
        }
        else if (currentTag == PRJ_CONFIG_SLEEP_SOUND_TAG)
        {
            if (chp > 0 && chp <= (sizeof(sleeparray) / sizeof(sleeparray[0])) && sleeparray[chp - 1] != NULL)
            {
                frameToRender = sleeparray[chp - 1];
                ESP_LOGD(TAG, "Showing frame for sleep sound chapter %d", chp);
            }
        }
        else
        {
            if (chp > 0 && chp <= (sizeof(charray) / sizeof(charray[0])) && charray[chp - 1] != NULL)
            {
                frameToRender = charray[chp - 1];
                ESP_LOGD(TAG, "Showing frame for audiobook chapter %d", chp);
            }
        }

        timerPeriod = 4000;

    }
    else
    {
        uint8_t animFrameIndex = currentFrameCounter - 1;

        if (animFrameIndex < totalFrames)
        {
            frameToRender = frameArray[animFrameIndex];
        }
        else
        {
            ESP_LOGE(TAG, "AudioPlaybackCb animFrameIndex out of bounds: %u (totalFrames: %u)", animFrameIndex, totalFrames);
            if (currentTag == PRJ_CONFIG_RADIO_TAG_ID)
            {
                if (chp > 0 && chp <= (sizeof(radioFrames) / sizeof(radioFrames[0])) && radioFrames[chp - 1] != NULL)
                    frameToRender = radioFrames[chp - 1];
            }
            else if (currentTag == PRJ_CONFIG_SLEEP_SOUND_TAG)
            {
                if (chp > 0 && chp <= (sizeof(sleeparray) / sizeof(sleeparray[0])) && sleeparray[chp - 1] != NULL)
                    frameToRender = sleeparray[chp - 1];
            }
            else
            {
                if (chp > 0 && chp <= (sizeof(charray) / sizeof(charray[0])) && charray[chp - 1] != NULL)
                    frameToRender = charray[chp - 1];
            }
        }

        if (currentFrameCounter < 7)
        {
            timerPeriod = 4000;
        }
        else
        {
            timerPeriod = 1000;
        }

    }

    if (frameToRender != NULL)
    {
        disp_render_image(*frameToRender);
    }
    else
    {
        xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
        r_ledmatrix.clear();
        l_ledmatrix.clear();
        r_ledmatrix.display();
        l_ledmatrix.display();
        xSemaphoreGive(i2cMutex);
        ESP_LOGD(TAG, "AudioPlaybackCb: Frame %u is NULL, cleared display.", currentFrameCounter);
    }

    safeChangeTimerPeriod(timerPeriod);

    portENTER_CRITICAL(&timerMux);
    frameCounter++;
    if (frameCounter >= totalFrames + 1)
    {
        frameCounter = 0;
        ESP_LOGD(TAG, "AudioPlaybackCb: Animation cycle complete, resetting frameCounter.");
    }
    portEXIT_CRITICAL(&timerMux);
}

static void disp_showAudioPlaybackScreen(void)
{
    safeDeleteTimer(); // Stop any previous timer
    portENTER_CRITICAL(&timerMux);
    frameCounter = 0; // Reset frame counter for this animation
    displayTimer = xTimerCreate("audioPlayback", pdMS_TO_TICKS(1000), pdTRUE, NULL, audioPlaybackCb);
    portEXIT_CRITICAL(&timerMux);

    if (displayTimer != NULL)
    {
        xTimerStart(displayTimer, 0);
        ESP_LOGD(TAG, "Audio playback animation started.");
    }
    else
    {
        ESP_LOGE(TAG, "Failed to create audioPlayback timer.");
    }
}
#endif

static void battLowCb(TimerHandle_t xTimer)
{
    static bool show = true;
    if (show)
    {
        disp_render_image(_30); // Show low battery icon
        show = false;
    }
    else
    {
        xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
        l_ledmatrix.clear();
        r_ledmatrix.clear();
        l_ledmatrix.display(); r_ledmatrix.display();
        xSemaphoreGive(i2cMutex);
        show = true;
    }
}

static void disp_showLowBatteryScreen(void)
{
    safeDeleteTimer(); // Stop any previous timer
    const uint32_t BLINK_PERIOD_MS = 1000;
    portENTER_CRITICAL(&timerMux);
    displayTimer = xTimerCreate("battLow", pdMS_TO_TICKS(BLINK_PERIOD_MS), pdTRUE, NULL, battLowCb);
    portEXIT_CRITICAL(&timerMux);

    if (displayTimer != NULL)
    {
        xTimerStart(displayTimer, 0);
        ESP_LOGD(TAG, "Low battery blinking started.");
    }
    else
    {
        ESP_LOGE(TAG, "Failed to create battLow timer.");
    }
}

static void sysInfoCb(TimerHandle_t xTimer)
{
    sysinfoActive = true;
    portENTER_CRITICAL(&timerMux);
    uint8_t currentFrameCounter = frameCounter;
    portEXIT_CRITICAL(&timerMux);

    const uint32_t FRAME_DELAY_MS = 2500; // Delay between frames (2 seconds)
    const uint32_t CLEAR_DELAY_MS = 500; // Delay before clearing after the last frame (5 seconds)

    ESP_LOGD(TAG, "Sys info timer callback: frameCounter = %u", currentFrameCounter);

    if (currentFrameCounter == 0)
    {
        // Show Battery Level Frame
        float batteryCharge = batterySm_getBatteryCharge();
        ESP_LOGD(TAG, "Sys info: Step 0 (Battery). Charge: %.1f%%", batteryCharge);
        if (batteryCharge < 0.0f) batteryCharge = 0.0f;
        if (batteryCharge > 100.0f) batteryCharge = 100.0f;

        uint8_t frameIndex = (uint8_t)((batteryCharge * 9) / 100);
        if (frameIndex > 9) frameIndex = 9;

        disp_render_image(*batteryFrames[frameIndex]);

        safeChangeTimerPeriod(FRAME_DELAY_MS);

        portENTER_CRITICAL(&timerMux);
        frameCounter++;
        portEXIT_CRITICAL(&timerMux);
        ESP_LOGD(TAG, "Sys info: Showing Battery (%u). Next frameCounter: %u. Next period: %" PRIu32 " ms", frameIndex, frameCounter, FRAME_DELAY_MS);
    }
    else if (currentFrameCounter < 5)
    {
        // Show Wifi State Frame
        tWiFiStates wifiState = wifiSm_getState();
        ESP_LOGD(TAG, "Sys info: Step 1 (Wifi). State: %u", wifiState);

        if (wifiState == E_WIFI_STATE_CONNECTED && currentFrameCounter > 3)
        {
            disp_render_image(_45);
        }
        else if (wifiState == E_WIFI_STATE_DISCONNECTED && currentFrameCounter > 3)
        {
            disp_render_image(_46);
        }
        else if (wifiState == E_WIFI_STATE_CONNECTING || wifiState == E_WIFI_STATE_RECONNECTING || currentFrameCounter < 4)
        {
                disp_render_image(*wifiConFrames[frameCounter]);
        }
         else { // WIFI state is IDLE, STOPPED, etc. Treat as disconnected for display purposes?
             disp_render_image(_46); // Show disconnected icon for other non-connected states
        }

        safeChangeTimerPeriod(CLEAR_DELAY_MS);

        portENTER_CRITICAL(&timerMux);
        frameCounter++;
        portEXIT_CRITICAL(&timerMux);
        ESP_LOGI(TAG, "Sys info: Showing Wifi. Next frameCounter: %u. Next period: %" PRIu32 " ms", frameCounter, CLEAR_DELAY_MS);
    }
    else // currentFrameCounter >= 2 (Finished the sequence)
    {
        ESP_LOGD(TAG, "Sys info sequence finished (frameCounter=%u), clearing display.", currentFrameCounter);
        disp_clearFull(); // This calls safeDeleteTimer() and sets state to NONE
        portENTER_CRITICAL(&timerMux);
        frameCounter = 0; // Reset for next time
        portEXIT_CRITICAL(&timerMux);
        sysinfoActive = false;
    }
}

static void disp_showSysInfo(void)
{
    safeDeleteTimer(); // Stop any previous timer
    portENTER_CRITICAL(&timerMux);
    frameCounter = 0; // Reset frame counter for this sequence
    displayTimer = xTimerCreate("sysInfo", pdMS_TO_TICKS(100), pdFALSE, NULL, sysInfoCb); // Start quickly
    portEXIT_CRITICAL(&timerMux);

    if (displayTimer != NULL)
    {
        xTimerStart(displayTimer, 0);
        ESP_LOGD(TAG, "System info sequence started.");
    }
    else
    {
        ESP_LOGE(TAG, "Failed to create sysInfo timer.");
    }
}

static void idleBlinkCb(TimerHandle_t xTimer)
{
    static bool show = true; // Static variable to toggle state

    if (show)
    {
        disp_render_image(_44); // Idle icon
    }
    else
    {
        xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
        l_ledmatrix.clear();
        r_ledmatrix.clear();
        l_ledmatrix.display(); r_ledmatrix.display();
        xSemaphoreGive(i2cMutex);
    }
    show = !show;
}

static void disp_showIdleScreen(void)
{
   ESP_LOGD(TAG, "Starting idle screen blinking");
   safeDeleteTimer(); // Stop any previous timer
   const uint32_t BLINK_PERIOD_MS = 1000;
   portENTER_CRITICAL(&timerMux);
   displayTimer = xTimerCreate("idleBlink", pdMS_TO_TICKS(BLINK_PERIOD_MS), pdTRUE, NULL, idleBlinkCb);
   portEXIT_CRITICAL(&timerMux);

   if (displayTimer != NULL)
   {
        xTimerStart(displayTimer, 0);
        ESP_LOGD(TAG, "Idle blinking started.");
   }
   else
   {
       ESP_LOGE(TAG, "Failed to create idleBlink timer.");
   }
}

// New timer callback function for WiFi disconnected debounce
static void wifiDisconnectedTimerCb(TimerHandle_t xTimer) {
    ESP_LOGI(TAG, "WiFi disconnected debounce timer fired. Queuing static DISCONNECTED frame.");
    // Now that the debounce period is over, queue the frame to be processed by the disp_task.
    // The disp_task will handle whether the display actually needs to change based on s_current_active_display_state.
    displayManager_displayFrame(E_DISP_FRAME_WIFI_DISCONNECTED_STATIC);
    // The timer is one-shot, so it stops automatically after firing.
}


static void disp_showFrame(eDispFrame frame)
{
    if(sysinfoActive == true)
    {
        return;
    }
    // Determine if the new frame should interrupt/replace the current display,
    // or if it's a temporary overlay (like PAUSE/PLAY).
    bool is_overlay_frame = (frame == E_DISP_FRAME_PAUSE_PLAY);

    // If the new frame is NOT an overlay, or if there is currently no timer-controlled state active,
    // then clear the display and stop any active timer before showing the new frame.
    // If the new frame IS an overlay AND a timer-controlled state IS active,
    // then skip the initial clear/stop.
    bool current_is_timer_state = is_timer_controlled_state(s_current_active_display_state);

    // Special handling for WIFI_DISCONNECTED_STATIC and WIFI_CONNECTED_STATIC:
    // If we receive the same static WiFi state that is currently active,
    // we don't need to do anything further. This prevents redundant rendering
    // if the same state is queued multiple times (e.g., by periodic check).
    if ((frame == E_DISP_FRAME_WIFI_DISCONNECTED_STATIC && s_current_active_display_state == E_DISP_FRAME_WIFI_DISCONNECTED_STATIC) ||
        (frame == E_DISP_FRAME_WIFI_CONNECTED_STATIC && s_current_active_display_state == E_DISP_FRAME_WIFI_CONNECTED_STATIC))
    {
         ESP_LOGD(TAG, "Received static WiFi frame %d, but display is already in this state. Skipping render.", frame);
         return; // Skip the rest of the function
    }


    // If clear is needed before showing the new frame...
    if (!is_overlay_frame || !current_is_timer_state) {
         disp_clearFull(); // This stops any timer and clears display, updates s_current_active_display_state to NONE
         ESP_LOGD(TAG, "Clearing display before showing frame %d.", frame);
    } else {
        ESP_LOGD(TAG, "Showing overlay frame %d over active timer state %d. Skipping initial clear.", frame, s_current_active_display_state);
        // When showing an overlay, we don't change s_current_active_display_state here.
        // It will remain the underlying state until the overlay is cleared, and the
        // periodic task determines the correct background state.
    }

    // After clearing (if needed), render the new frame and update state/flag
    switch (frame)
    {
    case E_DISP_FRAME_NONE:
    {
        disp_clearFull(); // Ensure state is NONE
    }
    break;
    case E_DISP_FRAME_VOLUME:
    {
        uint8_t vol = audioSm_getVolume();
        uint8_t frameIndex = 0;
        if (PRJ_CONFIG_AUDIO_MAX_VOLUME > PRJ_CONFIG_AUDIO_MIN_VOLUME) {
             frameIndex = (uint8_t)(((vol - PRJ_CONFIG_AUDIO_MIN_VOLUME) * 7) /
                                    (PRJ_CONFIG_AUDIO_MAX_VOLUME - PRJ_CONFIG_AUDIO_MIN_VOLUME));
             if (frameIndex > 7) frameIndex = 7;
        } else if (vol > PRJ_CONFIG_AUDIO_MIN_VOLUME) { // Handle case where MIN == MAX, show max icon if above min
             frameIndex = 7;
        }
        disp_render_image(*volumeFrames[frameIndex]);
        disp_clearFullScheduled(5); // Schedule clear after 5 seconds
        // s_current_active_display_state remains the underlying state (or NONE if cleared).
        // The periodic task will re-establish the correct background state after the clear.
    }
    break;
    case E_DISP_FRAME_SYS_INFO:
    {
        disp_showSysInfo(); // Starts the SYS_INFO sequence timer
        s_current_active_display_state = E_DISP_FRAME_SYS_INFO; // Update active state to the animating state
    }
    break;
    case E_DISP_FRAME_CHAPTER:
    {
        uint64_t currentTag = rfidSm_getCurrentTag();
        if (currentTag == PRJ_CONFIG_RADIO_TAG_ID)
        {
            disp_render_image(_12);
        }
        else if (currentTag == PRJ_CONFIG_SLEEP_SOUND_TAG)
        {
            disp_render_image(_14);
        }
        else
        {
            disp_render_image(_2);
        }
        disp_clearFullScheduled(5);
        // s_current_active_display_state remains the underlying state.
        // The periodic task will re-establish the correct background state after the clear.
    }
    break;
    case E_DISP_FRAME_ZIPPY:
    {
        disp_render_image(_2);
        disp_clearFullScheduled(2);
        // s_current_active_display_state remains the underlying state.
        // The periodic task will re-establish the correct background state after the clear.
    }
    break;
    case E_DISP_FRAME_LOW_BATTERY:
    {
        disp_showLowBatteryScreen(); // Starts the low battery blinking timer
        s_current_active_display_state = E_DISP_FRAME_LOW_BATTERY; // Update active state to the animating state
    }
    break;
    case E_DISP_FRAME_BATT_LEVEL:
    {
        float batteryCharge = batterySm_getBatteryCharge();
        uint8_t frameIndex;
        if (batteryCharge < 20.0f) frameIndex = 0;
        else if (batteryCharge < 30.0f) frameIndex = 1;
        else if (batteryCharge < 40.0f) frameIndex = 2;
        else if (batteryCharge < 50.0f) frameIndex = 3;
        else if (batteryCharge < 60.0f) frameIndex = 4;
        else if (batteryCharge < 70.0f) frameIndex = 5;
        else if (batteryCharge < 80.0f) frameIndex = 6;
        else if (batteryCharge < 90.0f) frameIndex = 7;
        else if (batteryCharge < 95.0f) frameIndex = 8;
        else frameIndex = 9;
        if (frameIndex > 9) frameIndex = 9;

        disp_render_image(*batteryFrames[frameIndex]);
        disp_clearFullScheduled(5);
        // s_current_active_display_state remains the underlying state.
        // The periodic task will re-establish the correct background state after the clear.
    }
    break;
    case E_DISP_FRAME_GOINGTOSLEEP:
    {
        disp_render_image(_3);
        disp_clearFullScheduled(5);
        s_current_active_display_state = E_DISP_FRAME_GOINGTOSLEEP;
        // s_current_active_display_state remains the underlying state.
        // The periodic task will re-establish the correct background state after the clear.
    }
    break;
    case E_DISP_FRAME_PAUSE_PLAY:
    {
        if (systemSm_getScene() == E_SCENE_ID_AUDIO_PLAYER)
        {
            if (audioSm_isPaused()) {
                // For pause state - show persistently
                safeDeleteTimer(); // <--- ADDED: Stop any active timer (like audio playback animation)
                disp_render_image(_PAUSE);
                s_current_active_display_state = E_DISP_FRAME_PAUSE_PLAY; // Mark as active state
                ESP_LOGD(TAG, "Showing PAUSE icon. Active state: %d", s_current_active_display_state);
            } else {
                // For play state - show briefly then return to audio player animation
                // safeDeleteTimer() is implicitly called by disp_clearFullScheduled(2) before starting the clear timer
                disp_render_image(_PLAY);
                disp_clearFullScheduled(2); // Show for 2 seconds then clear
                // s_current_active_display_state remains the underlying state (or NONE if cleared).
                // The periodic task will re-establish the correct background state after the clear.
                ESP_LOGD(TAG, "Showing PLAY icon briefly. Active state remains %d.", s_current_active_display_state);
            }
        } else {
            // If PAUSE_PLAY requested outside AUDIO_PLAYER scene, clear it
            disp_clearFull(); // This calls safeDeleteTimer() and sets state to NONE
            ESP_LOGD(TAG, "PAUSE_PLAY requested outside AUDIO_PLAYER scene. Clearing display. Active state: %d", s_current_active_display_state);
        }
    }
    break;
    case E_DISP_FRAME_NEXT_CHAPTER:
    case E_DISP_FRAME_PREV_CHAPTER:
    {
        s_current_active_display_state = E_DISP_FRAME_PREV_CHAPTER;
        uint8_t chp = audioSm_getChapterSelected();
        uint64_t currentTag = rfidSm_getCurrentTag();
        uint8_t maxChapters = 0;
        uint16_t (*frameArrayToUse[30])[8][16] = {0};
        uint16_t (*chArrayToUse[20])[8][16] = {0};
        uint8_t chArraySize = 0;
        bool useChapterArray = false;

        if (currentTag == PRJ_CONFIG_RADIO_TAG_ID) {
            maxChapters = PRJ_CONFIG_RADIO_MAX_CHANNELS;
             memcpy(chArrayToUse, radioFrames, sizeof(radioFrames));
             chArraySize = sizeof(radioFrames) / sizeof(radioFrames[0]);
             useChapterArray = true;
        } else if (currentTag == PRJ_CONFIG_SLEEP_SOUND_TAG) {
            maxChapters = PRJ_CONFIG_SLEEP_MAX_CHANNELS;
             memcpy(chArrayToUse, sleeparray, sizeof(sleeparray));
             chArraySize = sizeof(sleeparray) / sizeof(sleeparray[0]);
             useChapterArray = true;
        } else {
            maxChapters = audioSm_getMaxChapters();
             memcpy(frameArrayToUse, (frame == E_DISP_FRAME_NEXT_CHAPTER ? fwarray : bkarray), sizeof(bkarray));
             useChapterArray = false;
        }

        if (chp == 0) chp = 1;
        if (maxChapters > 0 && chp > maxChapters) chp = maxChapters;
        else if (maxChapters == 0) {
             disp_clearFull();
             ESP_LOGW(TAG, "Attempted to show chapter %u but maxChapters is 0 for tag %llu", audioSm_getChapterSelected(), currentTag);
             break;
        }

        uint16_t (*frameToRender)[8][16] = NULL;
        uint8_t frameIndex = chp - 1;

        if (useChapterArray) {
             if (frameIndex < chArraySize && chArrayToUse[frameIndex] != NULL) frameToRender = chArrayToUse[frameIndex];
             else ESP_LOGE(TAG, "Chapter frame not found for tag %llu, chapter %u (index %u)", currentTag, chp, frameIndex);
        } else {
             if (frameIndex < (sizeof(bkarray) / sizeof(bkarray[0])) && frameArrayToUse[frameIndex] != NULL) frameToRender = frameArrayToUse[frameIndex];
             else ESP_LOGE(TAG, "Audiobook transition frame (fw/bk) not found for chapter %u (index %u)", chp, frameIndex);
        }

        if (frameToRender != NULL) {
             disp_render_image(*frameToRender);
             disp_clearFullScheduled(5);
             // s_current_active_display_state remains the underlying state.
             // The periodic task will re-establish the correct background state after the clear.
        } else {
             disp_clearFull();
        }
    }
    break;
    case E_DISP_FRAME_OTA_COMPLETE:
    {
        disp_render_image(_1);
        disp_clearFullScheduled(5);
        // s_current_active_display_state remains the underlying state.
        // The periodic task will re-establish the correct background state after the clear.
    }
    break;
    case E_DISP_FRAME_WIFI: // WIFI state (can be connecting animation)
    {
        tWiFiStates wifiState = wifiSm_getState();
        if (wifiState == E_WIFI_STATE_CONNECTED)
        {
            disp_render_image(_45);
            disp_clearFullScheduled(5); // Show briefly then clear, periodic will handle background
            // s_current_active_display_state remains the underlying state.
        }
        else if (wifiState == E_WIFI_STATE_DISCONNECTED)
        {
            disp_render_image(_46);
            disp_clearFullScheduled(5); // Show briefly then clear, periodic will handle background
            // s_current_active_display_state remains the underlying state.
        }
        else if (wifiState == E_WIFI_STATE_CONNECTING || wifiState == E_WIFI_STATE_RECONNECTING)
        {
                wifiConnDisplay(); // Starts timer
                s_current_active_display_state = E_DISP_FRAME_WIFI; // Update active state to the animating state
        }
         else { // WIFI state is IDLE, STOPPED, etc. Treat as disconnected for display purposes?
             disp_render_image(_46); // Show disconnected icon for other non-connected states
             disp_clearFullScheduled(5); // Show briefly then clear, periodic will handle background
             // s_current_active_display_state remains the underlying state.
        }
    }
    break;
    case E_DISP_FRAME_WIFI_CONNECTED_STATIC:
    {
         // This state is intended for the periodic background check or direct event trigger
         // It doesn't need a scheduled clear in this case, as it's a persistent background.
         disp_render_image(_45); // Wifi Connected icon
         ESP_LOGD(TAG, "Showing static Wifi Connected icon.");
         s_current_active_display_state = E_DISP_FRAME_WIFI_CONNECTED_STATIC; // Update active state
    }
    break;
    case E_DISP_FRAME_WIFI_DISCONNECTED_STATIC:
    {
         // This state is intended for the periodic background check or direct event trigger
         // It doesn't need a scheduled clear in this case, as it's a persistent background.
         disp_render_image(_46); // Wifi Disconnected icon
         ESP_LOGD(TAG, "Showing static Wifi Disconnected icon.");
         s_current_active_display_state = E_DISP_FRAME_WIFI_DISCONNECTED_STATIC; // Update active state
    }
    break;
    case E_DISP_FRAME_AUDIO_PLAYER:
    {
        disp_showAudioPlaybackScreen(); // Starts timer
        s_current_active_display_state = E_DISP_FRAME_AUDIO_PLAYER; // Update active state to the animating state
    }
    break;
    case E_DISP_FRAME_IDLE_SCREEN:
   {
       disp_showIdleScreen(); // Starts timer
       s_current_active_display_state = E_DISP_FRAME_IDLE_SCREEN; // Update active state to the animating state
   }
    break;
    case E_DISP_FRAME_CHARGING:
    {
        if (batterySm_isCharging())
        {
            showBatteryCharging(); // Starts timer
            s_current_active_display_state = E_DISP_FRAME_CHARGING; // Update active state to the animating state
        } else {
             ESP_LOGW(TAG, "Received CHARGING frame but batterySm_isCharging() is false, clearing display.");
             disp_clearFull(); // Clear if charging state requested but not charging
        }
    }
    break;
    case E_DISP_FRAME_AUDIO_DOWNLOAD:
    {
        // disp_render_image(_audio_dwnld);
    }
    break;
    default:
    {
        ESP_LOGW(TAG, "Received unhandled display frame: %d, clearing display.", frame);
        disp_clearFull();
    }
    break;
    }
    ESP_LOGD(TAG, "Finished showing frame %d. Active display state is now %d.", frame, s_current_active_display_state);
}


static void disp_task(void *pvParameters) {
    _dispQ = xQueueCreate(DISP_QUEUE_SIZE, sizeof(eDispFrame));
    s_current_active_display_state = E_DISP_FRAME_NONE; // Initialize tracker
    uint8_t periodic_counter = 80; // ~2 second interval (20 * 100ms)

    if (xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(10))) {
        r_ledmatrix.setRotation(3);
        l_ledmatrix.setRotation(3);
        xSemaphoreGive(i2cMutex);
    }

    // Determine initial state
    eDispFrame initial_desired_state = E_DISP_FRAME_NONE;
    esp_reset_reason_t reset_reason = esp_reset_reason();

    if (batterySm_isCharging() && reset_reason != ESP_RST_DEEPSLEEP) {
        initial_desired_state = E_DISP_FRAME_CHARGING;
    } else if (!rfidSm_isTagAvailable()) {
         initial_desired_state = E_DISP_FRAME_SYS_INFO; // Show static battery level briefly if no tag
         // batteryLevelShown = true; // This is unused and removed.
    } else {
         initial_desired_state = E_DISP_FRAME_ZIPPY; // Show Zippy icon briefly if tag available
    }

    // Display the initial state. disp_showFrame updates s_current_active_display_state for timer states.
    // Static states like BATT_LEVEL and ZIPPY will be shown briefly and then cleared by disp_showFrame's
    // scheduled clear. The true persistent background state (like static WiFi or Idle) will be
    // established by the first periodic check cycle.
    disp_showFrame(initial_desired_state);


    sm_notificationRegister(SM_NOTIFICATION_BATTERY_CHARGING, batteryChargingCb);
    sm_notificationRegister(SM_NOTIFICATION_VOLUME, volumeChangedCb);
    sm_notificationRegister(SM_NOTIFICATION_PAUSE_RESUME, pauseResumeCb);
    sm_notificationRegister(SM_NOTIFICATION_RFID_AVAILABLE, rfidChangedCb);

    // Register event handlers for WiFi state changes
     ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifiStateChangedCb, NULL));
     ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &wifiStateChangedCb, NULL));


    while (true) {
        eDispFrame received_frame = E_DISP_FRAME_NONE;
        // Process new frames from queue with a timeout
        if (xQueueReceive(_dispQ, &received_frame, pdMS_TO_TICKS(10)) == pdPASS) {
            ESP_LOGD(TAG, "Received frame %d from queue. Current active state: %d", received_frame, s_current_active_display_state);

            bool received_is_timer_state = is_timer_controlled_state(received_frame);

            // If the received frame is a timer-controlled state AND it's the SAME state as the currently active state,
            // and the timer is running, reset frameCounter to restart the animation sequence.
            // This handles cases like re-triggering the charging animation.
            if (received_is_timer_state && received_frame == s_current_active_display_state) {
                 TimerHandle_t localTimer;
                 portENTER_CRITICAL(&timerMux);
                 localTimer = displayTimer;
                 portEXIT_CRITICAL(&timerMux);

                 if (localTimer != NULL && xTimerIsTimerActive(localTimer) == pdTRUE) {
                    ESP_LOGD(TAG, "Received same timer state %d. Timer is active. Resetting frameCounter to restart animation.", received_frame);
                     portENTER_CRITICAL(&timerMux);
                     frameCounter = 0;
                     portEXIT_CRITICAL(&timerMux);
                     // For animated states, restart the timer period if needed (e.g., wifi connecting).
                     // safeChangeTimerPeriod might be needed here depending on the animation logic.
                 } else {
                     // If timer is not active but state is the same timer state, it means the timer was stopped
                     // (e.g., charging stopped, audio paused). We should transition to the new state anyway,
                     // which will typically restart the timer if it's a timer-controlled state.
                     ESP_LOGD(TAG, "Received same timer state %d but timer not active! Forcing transition.", received_frame);
                     disp_showFrame(received_frame); // This will start the timer and update s_current_active_display_state
                 }
            } else{
                // Received a different frame (either timer or static), or a static frame that is the same as active,
                // or a timer state when current active is a static state.
                // In all other cases, transition the display.
                ESP_LOGD(TAG, "Transitioning display from state %d to %d.", s_current_active_display_state, received_frame);
                disp_showFrame(received_frame); // This stops previous timer if needed, and updates s_current_active_display_state for timer states
            }

        } else {
            // Queue empty. Periodic checks for background state machine.
            // This runs when no specific frame events are being processed.
            if (--periodic_counter == 0) {
                periodic_counter = 80; // Reset counter for ~2 second interval

                    if(bms_avail)
                    {
                        bms_getData(); // Update battery data periodically
                    }
                }
                 

                 uint8_t scene = systemSm_getScene();
                 bool charging = batterySm_isCharging();
                 bool battery_low = batterySm_isBatteryLow() && !batterySm_isCharging();
                 bool tag_available = rfidSm_isTagAvailable();
                 bool audio_playing_or_paused = audioSm_isPlayingTrack() || audioSm_isPaused();
                 tWiFiStates wifiState = wifiSm_getState();
                 float current_battery_charge = batterySm_getBatteryCharge();

                 eDispFrame desired_background_state = E_DISP_FRAME_NONE;

                 // Determine the desired background state based on prioritized conditions
                 // The periodic check determines the *ideal* background state,
                 // and queues it if it differs from the current active state.
                 // The debouncing for disconnected is handled by the timer.

                     
            // Priority 1: Critical Low Battery (<10%) AND NOT Charging -> Display OFF, System attempts Sleep
            if (current_battery_charge < PRJ_CONFIG_BATTERY_LOW_THRESHOLD && !charging) {
                desired_background_state = E_DISP_FRAME_NONE;
                // Note: system.c's batteryLowAlert is responsible for actually triggering the sleep process.
            }
            // Priority 2: Battery below Action Disabled Threshold (<15%) -> Specific display modes
            else if (current_battery_charge < PRJ_CONFIG_BATTERY_ACTION_DISABLED_THRESHOLD) {
                if (charging) {
                    // Battery <15% AND Charging -> Ghost Charging Animation
                    desired_background_state = E_DISP_FRAME_CHARGING;
                } else {
                    // Battery <15% AND NOT Charging -> Static Battery Icon
                    desired_background_state = E_DISP_FRAME_BATT_LEVEL;
                }
            }
            // Priority 4: Restricted Streaming Mode (15-25% NOT Charging) -> Static Battery Icon
            else if (current_battery_charge >= PRJ_CONFIG_BATTERY_ACTION_DISABLED_THRESHOLD &&
                     current_battery_charge <= PRJ_GHOST_MODE_MAX_PERCENT &&
                     !charging) {
                desired_background_state = E_DISP_FRAME_BATT_LEVEL;
            }

                else if (s_current_active_display_state == E_DISP_FRAME_GOINGTOSLEEP) {
                     desired_background_state = E_DISP_FRAME_GOINGTOSLEEP; // Priority 7: Static Battery Level (in IDLE, no tag)
                 }

                 else if (scene == E_SCENE_ID_SETUP) {
                     desired_background_state = E_DISP_FRAME_WIFI; // Priority 4: WiFi Connecting Animation (only in Setup)
                 }
                else if (s_current_active_display_state == E_DISP_FRAME_SYS_INFO ) {
                     desired_background_state = E_DISP_FRAME_SYS_INFO; // Priority 7: Static Battery Level (in IDLE, no tag)
                 }
                else if (s_current_active_display_state == E_DISP_FRAME_PREV_CHAPTER ) {
                     desired_background_state = E_DISP_FRAME_PREV_CHAPTER; // Priority 7: Static Battery Level (in IDLE, no tag)
                 }
                 else if (battery_low) {
                     desired_background_state = E_DISP_FRAME_LOW_BATTERY; // Priority 1: Low Battery Blinking
                 } 
                 else if (charging) {
                      if (scene != E_SCENE_ID_AUDIO_PLAYER) { // Charging animation if not in Audio Player
                         desired_background_state = E_DISP_FRAME_CHARGING;
                      }     
                else if (scene == E_SCENE_ID_AUDIO_PLAYER) {
                     if (audioSm_isPaused()) {
                         desired_background_state = E_DISP_FRAME_PAUSE_PLAY; // Priority for Paused
                     } else if (audioSm_isPlayingTrack()) {
                         desired_background_state = E_DISP_FRAME_AUDIO_PLAYER; // Priority for Playing
                     }
                    }
                 }
               else if (scene == E_SCENE_ID_AUDIO_PLAYER) {
                     if (audioSm_isPaused()) {
                         desired_background_state = E_DISP_FRAME_PAUSE_PLAY; // Priority for Paused
                     } else if (audioSm_isPlayingTrack()) {
                         desired_background_state = E_DISP_FRAME_AUDIO_PLAYER; // Priority for Playing
                     }
                    }
                 else if (wifiState == E_WIFI_STATE_CONNECTING || wifiState == E_WIFI_STATE_RECONNECTING) {
                     desired_background_state = E_DISP_FRAME_WIFI; // Priority 4: WiFi Connecting Animation (only in Setup)
                 }
                 // Check static WiFi status if no higher priority state applies.
                 // The periodic task queues the static WiFi state if needed,
                 // and disp_showFrame prevents redundant rendering if it's already active.
                //  else if (wifiState == E_WIFI_STATE_CONNECTED) {
                //      desired_background_state = E_DISP_FRAME_WIFI_CONNECTED_STATIC; // Priority 5: Static WiFi Connected
                //  } else if (wifiState == E_WIFI_STATE_DISCONNECTED) {
                //      // If WiFi is disconnected, the desired background is the static icon.
                //      // This handles cases where WiFi disconnects while a temporary overlay is shown.
                //      // The debounce timer already queued it, but if that frame was
                //      // overwritten by a temporary display, the periodic task ensures
                //      // it returns to the disconnected state.
                //       desired_background_state = E_DISP_FRAME_WIFI_DISCONNECTED_STATIC;
                //  }
                 // Fallback for IDLE scene if no higher priority or static WiFi status applies
                 else if (scene == E_SCENE_ID_IDLE) {
                     desired_background_state = E_DISP_FRAME_IDLE_SCREEN; // Priority 7: Static Battery Level (in IDLE, no tag)
                 }
                 // If none of the above match, desired_background_state remains E_DISP_FRAME_NONE.

                 // Check if the current active state matches the desired background state.
                 // If not, queue the desired background state to transition the display.
                 if (desired_background_state != s_current_active_display_state) {
                     // Avoid queuing NONE if we are already NONE
                     if (desired_background_state != E_DISP_FRAME_NONE || s_current_active_display_state != E_DISP_FRAME_NONE) {
                         ESP_LOGD(TAG, "Periodic check: State mismatch. Desired background state %d vs Active state %d. Queuing.",
                                 desired_background_state, s_current_active_display_state);
                         displayManager_displayFrame(desired_background_state);
                     }
                 } else {
                     // Current active state is the same as the desired background state.
                     // No queueing needed. For timer states, the timer is running. For static states,
                     // the image is already displayed.
                      ESP_LOGD(TAG, "Periodic check: Active state %d is correct. No queue needed.", s_current_active_display_state);
                 }
        }
        vTaskDelay(pdMS_TO_TICKS(50)); // Task runs every 100ms
    }
}

void displayManager_init(void)
{
    uint8_t fail = 0;
    ESP_LOGI(TAG, "Starting display");

    esp_err_t err = gpio_set_direction(PRJ_CONFIG_DISPLAY_SDB_PIN, GPIO_MODE_OUTPUT);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "SDB control for display cannot be initialized");
        return;
    }

    i2cMutex = xSemaphoreCreateMutex();

    if (i2cMutex == NULL)
    {
        ESP_LOGE(TAG, "Failed to create I2C mutex");
        return;
    }

    // Create the WiFi disconnected debounce timer once during init
     wifi_disconnected_debounce_timer = xTimerCreate("WifiDisconnDebounce",
                                                    pdMS_TO_TICKS(500), // Debounce period, e.g., 500ms
                                                    pdFALSE, // One-shot timer
                                                    NULL, // Timer ID (not used)
                                                    wifiDisconnectedTimerCb);
     if (wifi_disconnected_debounce_timer == NULL) {
         ESP_LOGE(TAG, "Failed to create WiFi disconnected debounce timer during init!");
         // System might still work, but debouncing won't.
     }


    displayManager_turnOn();
     vTaskDelay(pdMS_TO_TICKS(1000));
    bms_init();
    vTaskDelay(pdMS_TO_TICKS(10));

    xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
    l_ledmatrix.setMaster(true);
    if (!l_ledmatrix.begin(IS31FL3733_I2C_ADDR(ADDR_GND, ADDR_GND) >> 1, &interface))
    {
        ESP_LOGE(TAG, "<Left LED matrix init fail");
        systemSm_setSysError(E_SYS_ERR_DISPLAY_INIT_FAILED);
        fail++;
    }
    if (!r_ledmatrix.begin(IS31FL3733_I2C_ADDR(ADDR_VCC, ADDR_VCC) >> 1, &interface))
    {
        ESP_LOGE(TAG, "<Right LED matrix init fail");
        systemSm_setSysError(E_SYS_ERR_DISPLAY_INIT_FAILED);
        fail++;
    }
    xSemaphoreGive(i2cMutex);
    if (PRJ_CONFIG_DISPLAY_NUM == fail)
    {
        ESP_LOGE(TAG, "<No displays found; ending init now");
        return;
    }

    vTaskDelay(pdMS_TO_TICKS(10));

#if PRJ_CONFIG_DEV_TEST == 1
    ESP_LOGI(TAG, "<Displays have been setup correctly");
#endif

    xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
    r_ledmatrix.IS31FL3733_SetLEDMode(IS31FL3733_CS, IS31FL3733_SW, IS31FL3733_LED_MODE_PWM);
    l_ledmatrix.IS31FL3733_SetLEDMode(IS31FL3733_CS, IS31FL3733_SW, IS31FL3733_LED_MODE_PWM);

    for (uint8_t i_cs = 0; i_cs < 16; i_cs++)
    {
        for (uint8_t i_sw = 0; i_sw < 12; i_sw++)
        {
            r_ledmatrix.IS31FL3733_SetLEDState(i_cs, i_sw, IS31FL3733_LED_STATE_ON);
            l_ledmatrix.IS31FL3733_SetLEDState(i_cs, i_sw, IS31FL3733_LED_STATE_ON);
        }
    }
    xSemaphoreGive(i2cMutex);

#if PRJ_CONFIG_DEV_TEST == 1
    xSemaphoreTake(i2cMutex, portMAX_DELAY);
    r_ledmatrix.fillScreen(BRIGHT_RED_COLOUR);
    l_ledmatrix.fillScreen(BRIGHT_RED_COLOUR);
    r_ledmatrix.display();
    l_ledmatrix.display();
    vTaskDelay(pdMS_TO_TICKS(500));
    r_ledmatrix.fillScreen(BRIGHT_GREEN_COLOUR);
    l_ledmatrix.fillScreen(BRIGHT_GREEN_COLOUR);
    r_ledmatrix.display();
    l_ledmatrix.display();
    vTaskDelay(pdMS_TO_TICKS(500));
    r_ledmatrix.fillScreen(BRIGHT_BLUE_COLOUR);
    l_ledmatrix.fillScreen(BRIGHT_BLUE_COLOUR);
    r_ledmatrix.display();
    l_ledmatrix.display();
    vTaskDelay(pdMS_TO_TICKS(500));
    r_ledmatrix.clear();
    l_ledmatrix.clear();
    r_ledmatrix.display();
    l_ledmatrix.display();
    xSemaphoreGive(i2cMutex);
#endif

    xTaskCreatePinnedToCore(disp_task, "disp_task", 16384, NULL, 5, NULL, 0);
}

void displayManager_turnOn(void)
{
    gpio_set_level(PRJ_CONFIG_DISPLAY_SDB_PIN, 1);
    ESP_LOGI(TAG, "Display turned ON.");
    // if (bms_avail)
    // {
    //     bms.wake(); // Wake BMS when display turns on
    // }
}

void displayManager_turnOff(void)
{
    xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(PRJ_CONFIG_I2C_MUTEX_DELAY));
    r_ledmatrix.IS31FL3733_SetGCC(0x00);
    l_ledmatrix.IS31FL3733_SetGCC(0x00);
    xSemaphoreGive(i2cMutex);

    safeDeleteTimer(); // Stop any active display timer (animations/scheduled clears)
    s_current_active_display_state = E_DISP_FRAME_NONE;

    // Stop and delete the WiFi disconnected debounce timer
    if (wifi_disconnected_debounce_timer != NULL) {
        if (xTimerIsTimerActive(wifi_disconnected_debounce_timer)) {
            xTimerStop(wifi_disconnected_debounce_timer, 0);
        }
        xTimerDelete(wifi_disconnected_debounce_timer, 0);
        wifi_disconnected_debounce_timer = NULL; // Set handle to NULL after deleting
        ESP_LOGD(TAG, "WiFi disconnected debounce timer deleted.");
    }


    gpio_set_level(PRJ_CONFIG_DISPLAY_SDB_PIN, 0);
    ESP_LOGI(TAG, "Display turned OFF.");

    // if (bms_avail)
    // {
    //     bms.sleep(true); // Put BMS to sleep when display turns off
    // }
}

void displayManager_displayFrame(eDispFrame frame)
{
    if (_dispQ == NULL)
    {
        ESP_LOGE(TAG, "Display queue not initialized, cannot send frame %d", frame);
        return;
    }

    UBaseType_t queueSize = uxQueueMessagesWaiting(_dispQ);
    const UBaseType_t MAX_QUEUED_FRAMES = 5; // Keep queue from growing too large

    // Prune the queue if it's getting too large to avoid excessive delays.
    // Prioritize newer frames by removing older ones.
    while (queueSize >= MAX_QUEUED_FRAMES)
    {
        eDispFrame oldestFrame;
        // Try to remove the oldest item from the queue immediately.
        if (xQueueReceive(_dispQ, &oldestFrame, 0) == pdTRUE)
        {
            queueSize--;
             ESP_LOGD(TAG, "Pruning: Removed oldest frame (%d) from display queue. New size: %u", oldestFrame, queueSize);
        }
        else
        {
            // Should not happen if queueSize > 0, but safety break.
            ESP_LOGE(TAG, "Pruning: Failed to remove oldest frame from display queue unexpectedly (size %u >= %u).", queueSize, MAX_QUEUED_FRAMES);
            break; // Avoid infinite loop if xQueueReceive fails
        }
    }

    // Send the new frame to the queue
    if (xQueueSend(_dispQ, &frame, 0) != pdPASS)
    {
        ESP_LOGE(TAG, "Failed to send new frame %d to display queue (queue full after pruning?).", frame);
    } else {
        ESP_LOGD(TAG, "Sent frame %d to display queue. Current size: %u", frame, uxQueueMessagesWaiting(_dispQ));
    }
}

static void volumeChangedCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    ESP_LOGD(TAG, "Volume changed event received, queuing VOLUME frame.");
    displayManager_displayFrame(E_DISP_FRAME_VOLUME);
}

static void pauseResumeCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    ESP_LOGD(TAG, "Pause/Resume event received, queuing PAUSE_PLAY frame.");
    displayManager_displayFrame(E_DISP_FRAME_PAUSE_PLAY);
}

static void rfidChangedCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    ESP_LOGI(TAG, "RFID callback called");
    if (rfidSm_isTagAvailable())
    {
        ESP_LOGD(TAG, "RFID tag available, queuing CHAPTER frame.");
        displayManager_displayFrame(E_DISP_FRAME_CHAPTER); // Show chapter frame initially
    }
    else
    {
        ESP_LOGD(TAG, "RFID tag not available, queuing NONE frame (clear display).");
        displayManager_displayFrame(E_DISP_FRAME_NONE); // Queue clear display state
    }
}

static void batteryChargingCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    if (batterySm_isCharging())
    {
        ESP_LOGD(TAG, "Battery charging event received, queuing CHARGING frame.");
        displayManager_displayFrame(E_DISP_FRAME_CHARGING); // Queue charging animation state
    }
    else
    {
        ESP_LOGD(TAG, "Battery not charging event received, queuing NONE frame (clear display).");
        displayManager_displayFrame(E_DISP_FRAME_NONE); // Queue clear display state
    }
}

// New event handler for WiFi state changes
static void wifiStateChangedCb(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    static bool state = true;
    if (base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP && state) {
        wifiSm_setState(E_WIFI_STATE_CONNECTED);
        ESP_LOGI(TAG, "WiFi connected event received.");
        // Stop the debounce timer if it's active, as we are now connected.
        if (wifi_disconnected_debounce_timer != NULL && xTimerIsTimerActive(wifi_disconnected_debounce_timer)) {
            xTimerStop(wifi_disconnected_debounce_timer, 0);
            ESP_LOGD(TAG, "Stopped WiFi disconnected debounce timer on connect.");
        }
        state = false;
        // Queue the connected frame immediately.
        displayManager_displayFrame(E_DISP_FRAME_WIFI_CONNECTED_STATIC);
    } else if (base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED && !state ) {
        wifiSm_setState(E_WIFI_STATE_DISCONNECTED);
        state = true;
        ESP_LOGI(TAG, "WiFi disconnected event received. Starting/restarting debounce timer.");
        // Start or restart the debounce timer. This will cause the disconnected frame
        // to be queued *only* after the debounce period has passed without further disconnect events.
        if (wifi_disconnected_debounce_timer != NULL) {
            // Reset the timer. If it's not active, Start will start it.
            xTimerReset(wifi_disconnected_debounce_timer, 0);
        } else {
             ESP_LOGE(TAG, "WiFi disconnected debounce timer is NULL! Cannot debounce. Queuing disconnected frame immediately.");
             // Fallback: queue immediately if timer is not available.
             displayManager_displayFrame(E_DISP_FRAME_WIFI_DISCONNECTED_STATIC);
        }
    } else {
        // ESP_LOGI(TAG, "Unhandled WiFi event received (base=%s, id=%ld).", base, event_id);
    }
}