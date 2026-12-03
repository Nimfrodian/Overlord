#include "rtdp.h"
#include "mdll.h"
#include <cstring>

using namespace rtdb;

static tB rtdp_s_moduleInit_tB = false;
static tRTDP_INITDATA_STR rtdp_x_config_str = {};

// Origin of the operation that currently holds the mutex. Only accessed while holding it.
static tRTDP_ORIGIN_E rtdp_s_origin_E = RTDP_ORIGIN_PROGRAM;

static tB rtdp_x_overrideActive_aB[RTDB_SIZE] = {};
static tU32 rtdp_ti_ms_overrideDeadline_aU32[RTDB_SIZE] = {};

static tU32 rtdp_nr_blockedWrites_U32 = 0;
static tU32 rtdp_nr_suppressedErrors_U32 = 0;
static tB rtdp_s_externalErrWindowOpen_tB = false;
static tU32 rtdp_ti_ms_externalErrWindowStart_U32 = 0;
static tU32 rtdp_nr_externalErrInWindow_U32 = 0;

typedef struct
{
    const char* name_pc;
    tU32 apiId_U32;
} tRTDP_APIMAP_STR;

// RTDB reports errors as "rtdb::<operation>: <description>"
static const tRTDP_APIMAP_STR rtdp_x_apiMap_astr[] =
{
    {"configVar",       RTDP_API_RTDB_CONFIGVAR_U32},
    {"setVar",          RTDP_API_RTDB_SETVAR_U32},
    {"getVar",          RTDP_API_RTDB_GETVAR_U32},
    {"setVarArray",     RTDP_API_RTDB_SETVARARRAY_U32},
    {"getVarArray",     RTDP_API_RTDB_GETVARARRAY_U32},
    {"setVarControl",   RTDP_API_RTDB_SETVARCONTROL_U32},
    {"removeVar",       RTDP_API_RTDB_REMOVEVAR_U32},
    {"setVarQuality",   RTDP_API_RTDB_SETVARQUALITY_U32},
    {"setVarLimits",    RTDP_API_RTDB_SETVARLIMITS_U32},
    {"setVarUnit",      RTDP_API_RTDB_SETVARUNIT_U32},
    {"setVarComment",   RTDP_API_RTDB_SETVARCOMMENT_U32},
    {"getVarMetadata",  RTDP_API_RTDB_GETVARMETADATA_U32},
    {"quarantineVar",   RTDP_API_RTDB_QUARANTINEVAR_U32},
};

static tU32 rtdp_apiIdFromContext(const char* Context_pc)
{
    static const char prefix_ac[] = "rtdb::";
    tU32 apiId_U32 = RTDP_API_RTDB_UNKNOWN_U32;

    if ((NULL != Context_pc) && (0 == strncmp(Context_pc, prefix_ac, sizeof(prefix_ac) - 1)))
    {
        const char* name_pc = Context_pc + (sizeof(prefix_ac) - 1);
        const char* end_pc = strchr(name_pc, ':');
        size_t nameLength = (NULL != end_pc) ? (size_t) (end_pc - name_pc) : strlen(name_pc);

        for (size_t i = 0; i < (sizeof(rtdp_x_apiMap_astr) / sizeof(rtdp_x_apiMap_astr[0])); i++)
        {
            if ((strlen(rtdp_x_apiMap_astr[i].name_pc) == nameLength) && (0 == strncmp(name_pc, rtdp_x_apiMap_astr[i].name_pc, nameLength)))
            {
                apiId_U32 = rtdp_x_apiMap_astr[i].apiId_U32;
                break;
            }
        }
    }
    return apiId_U32;
}

static tERRH_ERRORTYPE_E rtdp_errorLevel(rtdb_error_t Error_E)
{
    tERRH_ERRORTYPE_E level_E = ERRH_ERROR_LOW;     // invalid ID, index or type, and configuration mistakes
    switch (Error_E)
    {
        case RTDB_ERR_ALLOCATION_FAILED:
        {
            level_E = ERRH_ERROR_CRITICAL;
            break;
        }
        case RTDB_ERR_CRC_MISMATCH:
        {
            level_E = ERRH_ERROR_HIGH;
            break;
        }
        case RTDB_ERR_VALUE_OUT_OF_RANGE:
        {
            level_E = ERRH_WARNING;
            break;
        }
        default:
        {
            break;
        }
    }
    return level_E;
}

// Errors caused by external access are reported only a few times per window so that they cannot flood the error buffer
static tB rtdp_externalErrorAllowed(void)
{
    tU32 ti_ms_now_U32 = rtdp_x_config_str.ti_ms_readTime_callback();
    if ((false == rtdp_s_externalErrWindowOpen_tB) || ((tU32) (ti_ms_now_U32 - rtdp_ti_ms_externalErrWindowStart_U32) >= RTDP_TI_MS_EXTERNAL_ERR_WINDOW_U32))
    {
        rtdp_s_externalErrWindowOpen_tB = true;
        rtdp_ti_ms_externalErrWindowStart_U32 = ti_ms_now_U32;
        rtdp_nr_externalErrInWindow_U32 = 0;
    }

    tB allowed_B = (rtdp_nr_externalErrInWindow_U32 < RTDP_NR_EXTERNAL_ERR_PER_WINDOW_U32);
    if (allowed_B)
    {
        rtdp_nr_externalErrInWindow_U32++;
    }
    return allowed_B;
}

// Called by the RTDB library while the mutex is held, so it must not use RTDB or the mutex
static void rtdp_errorCallback(rtdb_error_t Error_E, const char* Context_pc)
{
    tB limited_B = false;
    if ((RTDP_ORIGIN_EXTERNAL == rtdp_s_origin_E) && (RTDB_ERR_CRC_MISMATCH != Error_E) && (RTDB_ERR_ALLOCATION_FAILED != Error_E))
    {
        limited_B = !rtdp_externalErrorAllowed();
    }

    if (limited_B)
    {
        rtdp_nr_suppressedErrors_U32++;
    }
    else
    {
        const tU32 apiId_U32 = rtdp_apiIdFromContext(Context_pc);
        static_assert(RTDB_ERR_UNDEFINED < RTDP_DIAG_ERROR_STRIDE_U32, "RTDB error IDs must fit the CAN diagnostic mapping");
        if (static_cast<tU32>(Error_E) <= RTDB_ERR_UNDEFINED)
        {
            const tU32 errorId_U32 = ERRID_RTDB_LIBRARY_BASE + (apiId_U32 - RTDP_API_RTDB_UNKNOWN_U32) * RTDP_DIAG_ERROR_STRIDE_U32 + Error_E;
            errh_reportError(rtdp_errorLevel(Error_E), MODULE_RTDB, 0, apiId_U32, errorId_U32);
        }
        else
        {
            errh_reportError(ERRH_ERROR_LOW, MODULE_RTDB, static_cast<tU32>(Error_E),
                             RTDP_API_RTDB_UNKNOWN_U32, ERRID_RTDB_LIBRARY_INVALID_ERROR);
        }
    }
}

static void rtdp_resetTracking(void)
{
    for (tU32 i_U32 = 0; i_U32 < RTDB_SIZE; i_U32++)
    {
        rtdp_x_overrideActive_aB[i_U32] = false;
        rtdp_ti_ms_overrideDeadline_aU32[i_U32] = 0;
    }
    rtdp_s_origin_E = RTDP_ORIGIN_PROGRAM;
    rtdp_nr_blockedWrites_U32 = 0;
    rtdp_nr_suppressedErrors_U32 = 0;
    rtdp_s_externalErrWindowOpen_tB = false;
    rtdp_nr_externalErrInWindow_U32 = 0;
}

void rtdp_init(tRTDP_INITDATA_STR* RtdpCfg)
{
    if (true == rtdp_s_moduleInit_tB)
    {
        errh_reportError(ERRH_NOTIF, MODULE_RTDB, 0, RTDP_API_INIT_U32, ERRID_RTDB_INIT_ERRH_MODULE_ALREADY_INIT);
    }
    else if ((NULL == RtdpCfg) || (NULL == RtdpCfg->lock_callback) || (NULL == RtdpCfg->unlock_callback) ||
             (NULL == RtdpCfg->crc_callback) || (NULL == RtdpCfg->ti_ms_readTime_callback))
    {
        errh_reportError(ERRH_ERROR_CRITICAL, MODULE_RTDB, 0, RTDP_API_INIT_U32, ERRID_RTDB_INIT_ERRH_POINTER_IS_NULL);
    }
    else
    {
        rtdp_x_config_str = *RtdpCfg;
        rtdp_resetTracking();

        rtdb_init_t rtdbCfg = {};
        rtdbCfg.crc_handler = RtdpCfg->crc_callback;
        rtdbCfg.error_handler = rtdp_errorCallback;
        rtdb::init(rtdbCfg);

        tU32 problems_U32 = rtdp_configSchema();
        if (0 == problems_U32)
        {
            rtdp_s_moduleInit_tB = true;
        }
        else
        {
            errh_reportError(ERRH_ERROR_CRITICAL, MODULE_RTDB, problems_U32, RTDP_API_INIT_U32, ERRID_RTDB_INIT_SCHEMA);
        }
    }
}

void rtdp_deinit(void)
{
    for (tU32 i_U32 = 0; i_U32 < RTDB_SIZE; i_U32++)
    {
        if (NULL != rtdb_vars[i_U32].data)
        {
            rtdb::removeVar((rtdb_id_t) i_U32);
        }
    }
    rtdp_resetTracking();
    rtdp_s_moduleInit_tB = false;
}

tB rtdp_isInit(void)
{
    return rtdp_s_moduleInit_tB;
}

tU32 rtdp_getBlockedWriteCount(void)
{
    return rtdp_nr_blockedWrites_U32;
}

tU32 rtdp_getSuppressedErrorCount(void)
{
    return rtdp_nr_suppressedErrors_U32;
}

rtdb_error_t rtdp_lockDb(tRTDP_ORIGIN_E Origin)
{
    rtdb_error_t err = RTDB_OK;
    if (false == rtdp_s_moduleInit_tB)
    {
        errh_reportError(ERRH_ERROR_CRITICAL, MODULE_RTDB, 0, RTDP_API_LOCK_U32, ERRID_RTDB_LOCK_ERRH_MODULE_NOT_INIT);
        err = RTDB_ERR_MODULE_UNINITIALIZED;
    }
    else if (false == rtdp_x_config_str.lock_callback())
    {
        errh_reportError(ERRH_WARNING, MODULE_RTDB, 0, RTDP_API_LOCK_U32, ERRID_RTDB_LOCK_LOCK_FAILED);
        err = RTDP_ERR_LOCK_FAILED;
    }
    else
    {
        rtdp_s_origin_E = Origin;
    }
    return err;
}

rtdb_error_t rtdp_unlockDb(rtdb_id_t Id, rtdb_error_t Result)
{
    const tB blocked_B = (RTDB_ERR_OVERRIDDEN == Result);
    const tB blockedProgramWrite_B = blocked_B && (RTDP_ORIGIN_PROGRAM == rtdp_s_origin_E);

    if (RTDB_ERR_CRC_MISMATCH == Result)
    {
        rtdb::quarantineVar(Id);    // the error was reported by RTDB, now keep everybody from trusting the value
    }
    if (blockedProgramWrite_B)
    {
        rtdp_nr_blockedWrites_U32++;
    }

    rtdp_s_origin_E = RTDP_ORIGIN_PROGRAM;
    rtdp_x_config_str.unlock_callback();

    if (blocked_B)
    {
        if (blockedProgramWrite_B)
        {
            errh_reportError(ERRH_NOTIF, MODULE_RTDB, (uint32_t) Id, RTDP_API_WRITE_U32, ERRID_RTDB_WRITE_BLOCKED_WRITE);
        }
        Result = RTDB_OK;
    }
    return Result;
}

void rtdp_markOverridden(rtdb_id_t Id)
{
    if (Id < RTDB_SIZE)
    {
        rtdp_x_overrideActive_aB[Id] = true;
        rtdp_ti_ms_overrideDeadline_aU32[Id] = rtdp_x_config_str.ti_ms_readTime_callback() + RTDP_TI_MS_OVERRIDE_TIMEOUT_U32;
    }
}

rtdb_error_t rtdp_releaseOverride(rtdb_id_t Id)
{
    rtdb_error_t err = rtdp_lockDb(RTDP_ORIGIN_EXTERNAL);
    if (RTDB_OK == err)
    {
        err = rtdb::setVarControl(Id, RTDB_CONTROL_NORMAL);
        if ((RTDB_OK == err) && (Id < RTDB_SIZE))
        {
            rtdp_x_overrideActive_aB[Id] = false;
        }
        err = rtdp_unlockDb(Id, err);
    }
    return err;
}

void rtdp_run_5ms(void)
{
    if (false == rtdp_s_moduleInit_tB)
    {
        return;
    }

    const tU32 ti_ms_now_U32 = rtdp_x_config_str.ti_ms_readTime_callback();
    tB timedOut_aB[RTDB_SIZE] = {};
    tB anyTimedOut_B = false;

    if (RTDB_OK == rtdp_lockDb(RTDP_ORIGIN_PROGRAM))
    {
        for (tU32 i_U32 = 0; i_U32 < RTDB_SIZE; i_U32++)
        {
            if ((true == rtdp_x_overrideActive_aB[i_U32]) && (0 <= (tS32) (ti_ms_now_U32 - rtdp_ti_ms_overrideDeadline_aU32[i_U32])))
            {
                rtdp_x_overrideActive_aB[i_U32] = false;
                timedOut_aB[i_U32] = (RTDB_OK == rtdb::setVarControl((rtdb_id_t) i_U32, RTDB_CONTROL_NORMAL));
                anyTimedOut_B = anyTimedOut_B || timedOut_aB[i_U32];
            }
        }
        rtdp_unlockDb(RTDB_SIZE, RTDB_OK);
    }

    if (anyTimedOut_B)
    {
        for (tU32 i_U32 = 0; i_U32 < RTDB_SIZE; i_U32++)
        {
            if (timedOut_aB[i_U32])
            {
                errh_reportError(ERRH_NOTIF, MODULE_RTDB, i_U32, RTDP_API_RUN_U32, ERRID_RTDB_RUN_OVERRIDE_TIMEOUT);
            }
        }
    }
}

rtdb_error_t rtdp_setUnit(rtdb_id_t Id, const char* Unit)
{
    rtdb_error_t err = rtdp_lockDb(RTDP_ORIGIN_PROGRAM);
    if (RTDB_OK == err)
    {
        err = rtdp_unlockDb(Id, rtdb::setVarUnit(Id, Unit));
    }
    return err;
}

rtdb_error_t rtdp_setComment(rtdb_id_t Id, const char* StaticComment)
{
    rtdb_error_t err = rtdp_lockDb(RTDP_ORIGIN_PROGRAM);
    if (RTDB_OK == err)
    {
        err = rtdp_unlockDb(Id, rtdb::setVarComment(Id, StaticComment));
    }
    return err;
}

rtdb_error_t rtdp_setQuality(rtdb_id_t Id, rtdb_quality_t Quality, tRTDP_ORIGIN_E Origin)
{
    rtdb_error_t err = rtdp_lockDb(Origin);
    if (RTDB_OK == err)
    {
        err = rtdp_unlockDb(Id, rtdb::setVarQuality(Id, Quality));
    }
    return err;
}

rtdb_quality_t rtdp_getQuality(rtdb_id_t Id)
{
    rtdb_var_t metadata = {};
    rtdb_quality_t quality = RTDB_QUALITY_BAD;
    if (RTDB_OK == rtdp_getMetadata(Id, metadata))
    {
        quality = metadata.quality;
    }
    return quality;
}

rtdb_error_t rtdp_getMetadata(rtdb_id_t Id, rtdb_var_t& Out, tRTDP_ORIGIN_E Origin)
{
    rtdb_error_t err = rtdp_lockDb(Origin);
    if (RTDB_OK == err)
    {
        err = rtdp_unlockDb(Id, rtdb::getVarMetadata(Id, Out));
    }
    return err;
}
