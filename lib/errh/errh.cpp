#include "errh.h"
#include <atomic>
#include <mutex>
#include <vector>
//#include "esp_attr.h"
#include "mdll.h"

static tB errh_s_moduleInit_tB = false;

static std::vector<tERRH_ERRORDATA_STR> errh_x_errors_vstr(ERRH_NR_ERROR_BUFFER_SIZE_U32);  // list of currently active errors
static uint32_t errh_nr_activeErrorCount_U32 = 0;                                           // number of (unique) logged errors
static std::atomic<tERRH_ERRORTYPE_E> errh_latchedSeverity_E{ERRH_NOTIF};
static std::mutex errh_canMutex;
static std::mutex errh_historyMutex;
static tERRH_CANEVENT_STR errh_canQueue_astr[ERRH_CAN_QUEUE_CAPACITY_U32];
static uint32_t errh_canHead_U32 = 0;
static uint32_t errh_canCount_U32 = 0;
static uint32_t errh_canDropped_U32 = 0;
static uint32_t errh_canInvalid_U32 = 0;
static bool errh_canPreferQueued_B = false;
static bool errh_canPreferInvalid_B = false;

static void errh_latchSeverity(tERRH_ERRORTYPE_E ErrorLvl)
{
    if (ErrorLvl < ERRH_ERROR_CRITICAL || ErrorLvl > ERRH_WARNING)
    {
        return;
    }

    tERRH_ERRORTYPE_E current_E = errh_latchedSeverity_E.load(std::memory_order_relaxed);
    while (ErrorLvl < current_E &&
           !errh_latchedSeverity_E.compare_exchange_weak(current_E, ErrorLvl, std::memory_order_relaxed))
    {
    }
}

static int64_t errh_ti_us_fallbackSystemTime_S64(void)
{
    return 0;
}

static tVARS_TIMEDATA_STR errh_ti_us_fallbackGlobalTime_S64(void)
{
    tVARS_TIMEDATA_STR fallbackTimeData = {
        .year_U16 = 0,
        .month_U8 = 0,
        .day_U8 = 0,
        .hour_U8 = 0,
        .minute_U8 = 0,
        .second_U8 = 0,
    };
    return fallbackTimeData;
}

void errh_internalReportError(tERRH_ERRORTYPE_E ErrorLvl, uint32_t ModuleId, uint32_t InstanceId, uint32_t ApiId, uint32_t ErrorId);

static tERRH_INITDATA_STR errh_x_config_str =
{
    .ti_us_readSystemTimeCallback_S64 = errh_ti_us_fallbackSystemTime_S64,
    .ti_readCurrentGlobalTimeCallback_S64 = errh_ti_us_fallbackGlobalTime_S64,
    .reportErrorCallback = errh_internalReportError,
};

void errh_reportError(tERRH_ERRORTYPE_E ErrorLvl, uint32_t ModuleId, uint32_t InstanceId, uint32_t ApiId, uint32_t ErrorId)
{
    errh_latchSeverity(ErrorLvl);
    {
        std::lock_guard<std::mutex> lock(errh_canMutex);
        const uint32_t limit_U32 = (ERRH_ERROR_CRITICAL == ErrorLvl || ERRH_ERROR_HIGH == ErrorLvl)
            ? ERRH_CAN_QUEUE_CAPACITY_U32 : ERRH_CAN_QUEUE_CAPACITY_U32 - 8;
        if (ModuleId > UINT8_MAX || ErrorId > UINT16_MAX ||
            ErrorLvl <= ERRH_ERRORTYPE_UNDEF || ErrorLvl >= ERRH_COUNT ||
            (ModuleId == MODULE_ERRH && (ErrorId == ERRID_ERRH_CAN_QUEUE_OVERFLOW ||
                                         ErrorId == ERRID_ERRH_CAN_INVALID_EVENT)))
        {
            if (errh_canInvalid_U32 < UINT32_MAX)
            {
                errh_canInvalid_U32++;
            }
            errh_latchSeverity(ERRH_WARNING);
        }
        else if (errh_canCount_U32 >= limit_U32)
        {
            if (errh_canDropped_U32 < UINT32_MAX)
            {
                errh_canDropped_U32++;
            }
            errh_latchSeverity(ERRH_WARNING);
        }
        else
        {
            const uint32_t index_U32 = (errh_canHead_U32 + errh_canCount_U32) % ERRH_CAN_QUEUE_CAPACITY_U32;
            errh_canQueue_astr[index_U32] = {
                static_cast<uint8_t>(ModuleId),
                static_cast<uint8_t>(ErrorLvl),
                static_cast<uint16_t>(ErrorId),
                InstanceId,
            };
            errh_canCount_U32++;
        }
    }
    errh_x_config_str.reportErrorCallback(ErrorLvl, ModuleId, InstanceId, ApiId, ErrorId);
}

void errh_internalReportError(tERRH_ERRORTYPE_E ErrorLvl, uint32_t ModuleId, uint32_t InstanceId, uint32_t ApiId, uint32_t ErrorId)
{
    const tVARS_TIMEDATA_STR globalTime_str = errh_x_config_str.ti_readCurrentGlobalTimeCallback_S64();
    const int64_t timestamp_S64 = errh_x_config_str.ti_us_readSystemTimeCallback_S64();
    std::lock_guard<std::mutex> lock(errh_historyMutex);
    // if trying to write into last place, instead log that memory is full
    if ((ERRH_NR_ERROR_BUFFER_SIZE_U32 - 1) <= errh_nr_activeErrorCount_U32)
    {
        errh_latchSeverity(ERRH_WARNING);
        ErrorLvl = ERRH_WARNING;
        ModuleId = -1;
        InstanceId = -1;
        ApiId = -1;
        ErrorId = -1;
    }

    {
        // find if error already exists in the database, and if so, update timestamp and count
        tB moduleAlreadyPresent_tB = false;
        for (uint32_t i_U32 = 0; i_U32 < errh_nr_activeErrorCount_U32; i_U32++)
        {
            if ((ErrorLvl == errh_x_errors_vstr[i_U32].errorLvl) &&
                (ModuleId == errh_x_errors_vstr[i_U32].moduleId) &&
                (InstanceId == errh_x_errors_vstr[i_U32].instanceId) &&
                (ApiId == errh_x_errors_vstr[i_U32].apiId) &&
                (ErrorId == errh_x_errors_vstr[i_U32].errorId)
            )
            {
                if (errh_x_errors_vstr[i_U32].count_U8 < 255)
                {
                    errh_x_errors_vstr[i_U32].count_U8++;
                }
                errh_x_errors_vstr[i_U32].ti_globalTime = globalTime_str;
                errh_x_errors_vstr[i_U32].ti_us_timestamp = timestamp_S64;
                moduleAlreadyPresent_tB = true;
            }
        }
        // else save the new error data
        if (false == moduleAlreadyPresent_tB)
        {
            errh_x_errors_vstr[errh_nr_activeErrorCount_U32].moduleId = ModuleId;
            errh_x_errors_vstr[errh_nr_activeErrorCount_U32].instanceId = InstanceId;
            errh_x_errors_vstr[errh_nr_activeErrorCount_U32].apiId = ApiId;
            errh_x_errors_vstr[errh_nr_activeErrorCount_U32].errorId = ErrorId;
            errh_x_errors_vstr[errh_nr_activeErrorCount_U32].errorLvl = ErrorLvl;
            errh_x_errors_vstr[errh_nr_activeErrorCount_U32].ti_globalTime = globalTime_str;
            errh_x_errors_vstr[errh_nr_activeErrorCount_U32].ti_us_timestamp = timestamp_S64;
            errh_x_errors_vstr[errh_nr_activeErrorCount_U32].count_U8 = 1;
            errh_nr_activeErrorCount_U32++;
        }
    }
}

tERRH_ERRORDATA_STR errh_readError(uint32_t ErrorIndx)
{
    tERRH_ERRORDATA_STR errData_str =
    {
        .moduleId = 0,
        .instanceId = 0,
        .apiId = 0,
        .errorId = 0,
        .errorLvl = ERRH_ERRORTYPE_UNDEF,
        .ti_globalTime =
        {
            .year_U16 = 0,
            .month_U8 = 0,
            .day_U8 = 0,
            .hour_U8 = 0,
            .minute_U8 = 0,
            .second_U8 = 0,
        },
        .ti_us_timestamp = 0,
        .count_U8 = 0,
    };
    tB outOfBounds_tB;
    {
        std::lock_guard<std::mutex> lock(errh_historyMutex);
        outOfBounds_tB = errh_nr_activeErrorCount_U32 <= ErrorIndx;
        if (!outOfBounds_tB)
        {
            errData_str = errh_x_errors_vstr[ErrorIndx];
        }
    }
    if (outOfBounds_tB)
    {
        errh_reportError(ERRH_WARNING, MODULE_ERRH, 0, ERRH_API_READ_ERROR_U32, ERRID_ERRH_READ_ERROR_READ_INDEX_OUT_OF_BOUNDS);
    }
    return errData_str;
}

uint32_t errh_readReportedErrorCount(void)
{
    std::lock_guard<std::mutex> lock(errh_historyMutex);
    return errh_nr_activeErrorCount_U32;
}

tERRH_ERRORTYPE_E errh_readLatchedSeverity(void)
{
    return errh_latchedSeverity_E.load(std::memory_order_relaxed);
}

void errh_clearErrorCount(void)
{
    std::lock_guard<std::mutex> lock(errh_historyMutex);
    errh_nr_activeErrorCount_U32 = 0;
}

void errh_deinit(void)
{
    errh_s_moduleInit_tB = false;

    tERRH_ERRORDATA_STR emptyData_str =
    {
        .moduleId = 0,
        .instanceId = 0,
        .apiId = 0,
        .errorId = 0,
        .errorLvl = ERRH_ERRORTYPE_UNDEF,
        .ti_globalTime =
        {
            .year_U16 = 0,
            .month_U8 = 0,
            .day_U8 = 0,
            .hour_U8 = 0,
            .minute_U8 = 0,
            .second_U8 = 0,
        },
        .ti_us_timestamp = 0,
        .count_U8 = 0,
    };
    {
        std::lock_guard<std::mutex> lock(errh_historyMutex);
        for (uint32_t i_U32 = 0; i_U32 < ERRH_NR_ERROR_BUFFER_SIZE_U32; i_U32++)
        {
            errh_x_errors_vstr[i_U32] = emptyData_str;
        }
        errh_nr_activeErrorCount_U32 = 0;
    }
}

tB errh_canPeek(tERRH_CANEVENT_STR& Event_str)
{
    std::lock_guard<std::mutex> lock(errh_canMutex);
    if ((!errh_canPreferQueued_B || errh_canCount_U32 == 0) &&
        (errh_canDropped_U32 > 0 || errh_canInvalid_U32 > 0))
    {
        if (errh_canInvalid_U32 > 0 && (errh_canPreferInvalid_B || errh_canDropped_U32 == 0))
        {
            Event_str = {MODULE_ERRH, ERRH_WARNING, ERRID_ERRH_CAN_INVALID_EVENT, errh_canInvalid_U32};
        }
        else
        {
            Event_str = {MODULE_ERRH, ERRH_WARNING, ERRID_ERRH_CAN_QUEUE_OVERFLOW, errh_canDropped_U32};
        }
        return true;
    }
    if (errh_canCount_U32 > 0)
    {
        Event_str = errh_canQueue_astr[errh_canHead_U32];
        return true;
    }
    return false;
}

void errh_canPop(const tERRH_CANEVENT_STR& Event_str)
{
    std::lock_guard<std::mutex> lock(errh_canMutex);
    if (MODULE_ERRH == Event_str.moduleId_U8 && ERRID_ERRH_CAN_QUEUE_OVERFLOW == Event_str.errorId_U16)
    {
        errh_canDropped_U32 -= Event_str.instanceId_U32;
        errh_canPreferInvalid_B = true;
        errh_canPreferQueued_B = true;
    }
    else if (MODULE_ERRH == Event_str.moduleId_U8 && ERRID_ERRH_CAN_INVALID_EVENT == Event_str.errorId_U16)
    {
        errh_canInvalid_U32 -= Event_str.instanceId_U32;
        errh_canPreferInvalid_B = false;
        errh_canPreferQueued_B = true;
    }
    else if (errh_canCount_U32 > 0)
    {
        errh_canHead_U32 = (errh_canHead_U32 + 1) % ERRH_CAN_QUEUE_CAPACITY_U32;
        errh_canCount_U32--;
        errh_canPreferQueued_B = false;
    }
}

void errh_init(tERRH_INITDATA_STR* ErrhCfg)
{
    if (true == errh_s_moduleInit_tB)
    {
        errh_reportError(ERRH_NOTIF, MODULE_ERRH, 0, ERRH_API_INIT_U32, ERRID_ERRH_INIT_ERRH_MODULE_ALREADY_INIT);
    }
    else if (nullptr == ErrhCfg)
    {
        errh_reportError(ERRH_ERROR_CRITICAL, MODULE_ERRH, 0, ERRH_API_INIT_U32, ERRID_ERRH_INIT_NULL_CONFIG);
    }
    else
    {
        errh_x_config_str.ti_us_readSystemTimeCallback_S64 = ErrhCfg->ti_us_readSystemTimeCallback_S64;
        errh_x_config_str.ti_readCurrentGlobalTimeCallback_S64 = ErrhCfg->ti_readCurrentGlobalTimeCallback_S64;

        errh_x_config_str.reportErrorCallback = (ERRH_INTERNAL_CALLBACK == ErrhCfg->reportErrorCallback)
            ? errh_internalReportError : ErrhCfg->reportErrorCallback;
        errh_s_moduleInit_tB = true;
    }
}