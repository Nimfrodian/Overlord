#include "stled.h"

tSTLED_OUTPUTS_STR stled_getOutputs(tB Starting_tB, tERRH_ERRORTYPE_E Severity_E, uint64_t Time_us_U64)
{
    const tB blinkOn_tB = (Time_us_U64 % STLED_BLINK_PERIOD_US) < STLED_BLINK_ON_US;
    tSTLED_OUTPUTS_STR outputs_str = {};

    if (ERRH_ERROR_CRITICAL == Severity_E || ERRH_ERROR_HIGH == Severity_E)
    {
        outputs_str.red_tB = true;
    }
    else if (Starting_tB)
    {
        outputs_str.yellow_tB = true;
    }
    else if (ERRH_ERROR_LOW == Severity_E || ERRH_WARNING == Severity_E)
    {
        outputs_str.yellow_tB = blinkOn_tB;
    }
    else
    {
        outputs_str.green_tB = blinkOn_tB;
    }
    return outputs_str;
}
