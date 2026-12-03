#include "dimh.h"
#include "rtdp.h"
#include "mdll.h"

using namespace rtdb;

static_assert(DIMH_NUM_OF_DIMMERS_U32 == RTDB_DIMH_X_DIMMERTRSHLD_SIZE, "Dimmer count and the RTDB schema must match");
static_assert(DIMH_NUM_OF_DIMMERS_U32 == RTDB_DIMH_X_DIMMERON_SIZE, "Dimmer count and the RTDB schema must match");
static_assert(DIMH_NUM_OF_DIMMERS_U32 == RTDB_DIMH_X_TXDIMMERVAL_SIZE, "Dimmer count and the RTDB schema must match");
static_assert(DIMH_NUM_OF_DIMMERS_U32 == RTDB_DIMH_S_TXDIMMERRDYFLAG_SIZE, "Dimmer count and the RTDB schema must match");

static tB dimh_s_moduleInit_tB = false;

static tB dimh_s_prevGpioStatesValid_tB = false;    ///< previous states are known once the inputs have been read
static tU32 dimh_s_prevGpioStates = 0;

void dimh_init(tDIMH_INITDATA_STR* dimhCfg)
{
    if (true == dimh_s_moduleInit_tB)
    {
        errh_reportError(ERRH_NOTIF, MODULE_DIMH, 0, DIMH_API_INIT_U32, ERRID_DIMH_INIT_ERRH_MODULE_ALREADY_INIT);
    }
    else if (NULL == dimhCfg)
    {
        errh_reportError(ERRH_ERROR_CRITICAL, MODULE_DIMH, 0, DIMH_API_INIT_U32, ERRID_DIMH_INIT_ERRH_POINTER_IS_NULL);
    }
    else
    {
        // TODO: checks config in NVS and updates RTDB accordingly
        dimh_s_prevGpioStatesValid_tB = false;
        dimh_s_moduleInit_tB = true;
    }
}

void dimh_deinit(void)
{
    dimh_s_prevGpioStatesValid_tB = false;
    dimh_s_prevGpioStates = 0;
    dimh_s_moduleInit_tB = false;
}

void dimh_run_5ms(void)
{
    // the input states are only valid once DIOM has read them. Until then nobody pressed anything.
    if (RTDB_QUALITY_GOOD != rtdp_getQuality(RTDB_DIOM_X_INPUTSTATES))
    {
        return;
    }

    // monitors GPIO states and invert requests and prepares RTDB data accordingly
    tU32 dimh_s_currGpioStates = rtdp_read<uint32_t>(RTDB_DIOM_X_INPUTSTATES);
    if (false == dimh_s_prevGpioStatesValid_tB)
    {
        dimh_s_prevGpioStates = dimh_s_currGpioStates;
        dimh_s_prevGpioStatesValid_tB = true;
    }

    for (tU32 i = 0; i < DIMH_NUM_OF_DIMMERS_U32; i++)
    {
        tB prevState = (dimh_s_prevGpioStates >> i) & (0x01);
        tB currState = (dimh_s_currGpioStates >> i) & (0x01);
        if (prevState != currState)
        {
            tU16 newDimVal_U16 = 0;
            if (rtdp_read<uint16_t>(RTDB_DIMH_X_TXDIMMERVAL, i) > rtdp_read<uint16_t>(RTDB_DIMH_X_DIMMERTRSHLD, i))
            {
                newDimVal_U16 = rtdp_read<uint16_t>(RTDB_DIMH_X_DIMMERTRSHLD, i);
            }
            else
            {
                newDimVal_U16 = rtdp_read<uint16_t>(RTDB_DIMH_X_DIMMERON, i);
            }
            rtdp_write<uint16_t>(RTDB_DIMH_X_TXDIMMERVAL, newDimVal_U16, i);

            rtdp_write<tB>(RTDB_DIMH_S_TXDIMMERRDYFLAG, true, i);
        }
    }
    dimh_s_prevGpioStates = dimh_s_currGpioStates;
}