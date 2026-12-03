#pragma once

#include "errh.h"

const uint64_t STLED_BLINK_PERIOD_US = 1000000U;
const uint64_t STLED_BLINK_ON_US = STLED_BLINK_PERIOD_US / 2;

typedef struct
{
    tB green_tB;
    tB yellow_tB;
    tB red_tB;
} tSTLED_OUTPUTS_STR;

/// Returns the LED outputs for startup or the highest severity latched since boot.
tSTLED_OUTPUTS_STR stled_getOutputs(tB Starting_tB, tERRH_ERRORTYPE_E Severity_E, uint64_t Time_us_U64);
