// Overlord RTDB configuration: type, size, limits, default, unit, comment and initial quality of every variable in
// include/rtdb_vars.h. Variables that get their value from hardware or from another module start as UNRELIABLE
// and become GOOD when the first valid value is written; configuration values and flags start as GOOD.

#include "rtdp.h"
#include <cfloat>
#include <climits>

using namespace rtdb;

static tU32 rtdp_x_configCount_aU32[RTDB_SIZE];

// returns the number of problems (0 or 1)
template<typename T>
static tU32 rtdp_config(rtdb_id_t Id, T Default, T Min, T Max, uint32_t Size, const char* Unit, const char* Comment, rtdb_quality_t Quality)
{
    tU32 problems_U32 = 0;
    if (Id < RTDB_SIZE)
    {
        rtdp_x_configCount_aU32[Id]++;
    }
    else
    {
        problems_U32++;
    }

    if (RTDB_OK != rtdb::configVar<T>(Id, Default, Min, Max, Size, Unit, Comment, Quality))
    {
        problems_U32++;
    }
    return problems_U32;
}

static const char* const rtdp_x_sdm120mComment_apc[RTDB_MBCM_SDM120M_METER_COUNT] =
{
    "SDM120M readings as 32 bit float, for module 0",
    "SDM120M readings as 32 bit float, for module 1",
    "SDM120M readings as 32 bit float, for module 2",
    "SDM120M readings as 32 bit float, for module 3",
    "SDM120M readings as 32 bit float, for module 4",
    "SDM120M readings as 32 bit float, for module 5",
    "SDM120M readings as 32 bit float, for module 6",
    "SDM120M readings as 32 bit float, for module 7",
    "SDM120M readings as 32 bit float, for module 8",
    "SDM120M readings as 32 bit float, for module 9",
    "SDM120M readings as 32 bit float, for module 10",
    "SDM120M readings as 32 bit float, for module 11",
    "SDM120M readings as 32 bit float, for module 12",
    "SDM120M readings as 32 bit float, for module 13",
    "SDM120M readings as 32 bit float, for module 14",
    "SDM120M readings as 32 bit float, for module 15",
    "SDM120M readings as 32 bit float, for module 16",
    "SDM120M readings as 32 bit float, for module 17",
    "SDM120M readings as 32 bit float, for module 18",
    "SDM120M readings as 32 bit float, for module 19",
};

tU32 rtdp_configSchema(void)
{
    tU32 problems_U32 = 0;

    for (tU32 i_U32 = 0; i_U32 < RTDB_SIZE; i_U32++)
    {
        rtdp_x_configCount_aU32[i_U32] = 0;
    }

    // CANM
    problems_U32 += rtdp_config<bool>(RTDB_CANM_S_RXRELAYINVERTREQ, false, false, true, RTDB_CANM_S_RXRELAYINVERTREQ_SIZE, "", "Relay invert requests", RTDB_QUALITY_UNRELIABLE);
    problems_U32 += rtdp_config<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0, 0, 1000, RTDB_CANM_X_RXACTDIMMVAL_SIZE, "", "Actual dimmer value in 0.1 prcnt as received on CAN", RTDB_QUALITY_UNRELIABLE);
    problems_U32 += rtdp_config<bool>(RTDB_CANM_S_TXGPIOSTATES, false, false, true, RTDB_CANM_S_TXGPIOSTATES_SIZE, "", "State of GPIOs", RTDB_QUALITY_UNRELIABLE);
    problems_U32 += rtdp_config<bool>(RTDB_CANM_S_TXRELAYSTATES, false, false, true, RTDB_CANM_S_TXRELAYSTATES_SIZE, "", "State of relays", RTDB_QUALITY_UNRELIABLE);

    // DIMH
    problems_U32 += rtdp_config<uint16_t>(RTDB_DIMH_X_DIMMERTRSHLD, 0, 0, 1000, RTDB_DIMH_X_DIMMERTRSHLD_SIZE, "", "Dimmer treshold. If actual value is below this treshold the dimmer is considered OFF", RTDB_QUALITY_GOOD);
    problems_U32 += rtdp_config<uint16_t>(RTDB_DIMH_X_DIMMERON, 500, 0, 1000, RTDB_DIMH_X_DIMMERON_SIZE, "", "Dimmer ON value. When dimmer is set to ON this value is used to set the dimmer", RTDB_QUALITY_GOOD);
    problems_U32 += rtdp_config<uint16_t>(RTDB_DIMH_X_TXDIMMERVAL, 0, 0, 1000, RTDB_DIMH_X_TXDIMMERVAL_SIZE, "", "Dimmer value in 0.1 prcnt", RTDB_QUALITY_GOOD);
    problems_U32 += rtdp_config<uint32_t>(RTDB_DIMH_TI_MS_TXDIMMERTIME, 1000, 0, UINT32_MAX, RTDB_DIMH_TI_MS_TXDIMMERTIME_SIZE, "ms", "Dimming time in ms for both on and off", RTDB_QUALITY_GOOD);
    problems_U32 += rtdp_config<bool>(RTDB_DIMH_S_TXDIMMERRDYFLAG, false, false, true, RTDB_DIMH_S_TXDIMMERRDYFLAG_SIZE, "", "Dimmer data ready flag. Set by DIMH, cleared by CANM", RTDB_QUALITY_GOOD);

    // DIOM
    problems_U32 += rtdp_config<uint32_t>(RTDB_DIOM_TI_US_COOLDOWNPERIOD, 3000, 10, 100000, RTDB_DIOM_TI_US_COOLDOWNPERIOD_SIZE, "us", "Time in us for how long the signal has to settle before change to it can be registered again.", RTDB_QUALITY_GOOD);
    problems_U32 += rtdp_config<uint32_t>(RTDB_DIOM_TI_US_TASKTIME, 500, 10, 100000, RTDB_DIOM_TI_US_TASKTIME_SIZE, "us", "Time in us between task execution", RTDB_QUALITY_GOOD);
    problems_U32 += rtdp_config<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 0, 0, UINT32_MAX, RTDB_DIOM_X_INPUTSTATES_SIZE, "", "States of the inputs as 32 bit mask", RTDB_QUALITY_UNRELIABLE);

    // MBCM
    problems_U32 += rtdp_config<uint32_t>(RTDB_MBCM_TI_US_TASKPERIODRELAY, 2000, 10, 100000, RTDB_MBCM_TI_US_TASKPERIODRELAY_SIZE, "us", "Time in us between Modbus messages for Relay modules", RTDB_QUALITY_GOOD);
    problems_U32 += rtdp_config<uint32_t>(RTDB_MBCM_TI_US_TASKPERIODPWRMETER, 50000, 10, 1000000, RTDB_MBCM_TI_US_TASKPERIODPWRMETER_SIZE, "us", "Time in us between Modbus messages for Power Meter modules", RTDB_QUALITY_GOOD);
    problems_U32 += rtdp_config<uint8_t>(RTDB_MBCM_X_DESIREDRELAYSTATES, 0, 0, 0xFF, RTDB_MBCM_X_DESIREDRELAYSTATES_SIZE, "", "Desired relay states as 8 bit mask, 1 for each relay module. Max 16 relay modules for a total of 128 relays", RTDB_QUALITY_UNRELIABLE);
    problems_U32 += rtdp_config<uint8_t>(RTDB_MBCM_X_ACTUALRELAYSTATES, 0, 0, 0xFF, RTDB_MBCM_X_ACTUALRELAYSTATES_SIZE, "", "Actual relay states as 8 bit mask, 1 for each relay module. Max 16 relay modules for a total of 128 relays", RTDB_QUALITY_UNRELIABLE);
    for (tU32 meter_U32 = 0; meter_U32 < RTDB_MBCM_SDM120M_METER_COUNT; meter_U32++)
    {
        // all meters have the same size, see rtdb_vars.h
        problems_U32 += rtdp_config<float>((rtdb_id_t) (RTDB_MBCM_X_SDM120MREADINGS_0 + meter_U32), 0.0f, -FLT_MAX, FLT_MAX, RTDB_MBCM_X_SDM120MREADINGS_0_SIZE, "", rtdp_x_sdm120mComment_apc[meter_U32], RTDB_QUALITY_UNRELIABLE);
    }

    // every ID has to be configured exactly once
    for (tU32 i_U32 = 0; i_U32 < RTDB_SIZE; i_U32++)
    {
        if (1 != rtdp_x_configCount_aU32[i_U32])
        {
            problems_U32++;
        }
    }
    return problems_U32;
}
