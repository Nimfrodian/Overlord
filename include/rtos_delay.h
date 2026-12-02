/*
*   Task delay helper and build checks for the FreeRTOS tick configuration
*/

#pragma once

#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Delays below one tick round down to 0 ticks, which makes a task spin without ever sleeping.
// Millisecond delays in this project assume at least a 1 ms tick.
static_assert(CONFIG_FREERTOS_HZ >= 1000, "CONFIG_FREERTOS_HZ must be at least 1000 - check that sdkconfig.esp32_board_deploy is the sdkconfig in use");

/// Delays the calling task for the given time, but never less than one tick
#define RTOS_DELAY_MS(ti_ms_U32) \
    vTaskDelay(((pdMS_TO_TICKS(ti_ms_U32)) > 0) ? (pdMS_TO_TICKS(ti_ms_U32)) : 1)
