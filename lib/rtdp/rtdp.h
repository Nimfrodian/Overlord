/*
*   Real Time Database platform module
*
*   Overlord's integration of the RTDB library (components/rtdb): it configures the schema from
*   include/rtdb_vars.h, serializes access with a mutex, provides the CRC callback, maps RTDB errors to
*   the error handler and implements the override rules. Modules access the database only through this
*   module and never call the RTDB library directly.
*
*   Override rules
*   - While a variable is overridden only the external writer (DMAS) changes its value.
*   - Writes by the program are not applied but are kept as shadow values and reported as success.
*     They are counted (rtdp_getBlockedWriteCount) and reported to the error handler as a notification.
*   - Releasing the override restores the shadow values.
*   - An override is released by an explicit command or RTDP_TI_MS_OVERRIDE_TIMEOUT_U32 after the last
*     override write to the variable, so a lost host link cannot leave a variable overridden.
*/

#pragma once

#include "rtdb.h"
#include "errh.h"
#include "vars.h"

#define RTDP_API_INIT_U32                       ((uint32_t) 1)
#define RTDP_API_RUN_U32                        ((uint32_t) 2)
#define RTDP_API_LOCK_U32                       ((uint32_t) 3)
#define RTDP_API_WRITE_U32                      ((uint32_t) 4)
#define RTDP_API_OVERRIDE_U32                   ((uint32_t) 5)

// RTDB library operations, used as the API ID of errors that the library reports
#define RTDP_API_RTDB_UNKNOWN_U32               ((uint32_t) 20)
#define RTDP_API_RTDB_CONFIGVAR_U32             ((uint32_t) 21)
#define RTDP_API_RTDB_SETVAR_U32                ((uint32_t) 22)
#define RTDP_API_RTDB_GETVAR_U32                ((uint32_t) 23)
#define RTDP_API_RTDB_SETVARARRAY_U32           ((uint32_t) 24)
#define RTDP_API_RTDB_GETVARARRAY_U32           ((uint32_t) 25)
#define RTDP_API_RTDB_SETVARCONTROL_U32         ((uint32_t) 26)
#define RTDP_API_RTDB_REMOVEVAR_U32             ((uint32_t) 27)
#define RTDP_API_RTDB_SETVARQUALITY_U32         ((uint32_t) 28)
#define RTDP_API_RTDB_SETVARLIMITS_U32          ((uint32_t) 29)
#define RTDP_API_RTDB_SETVARUNIT_U32            ((uint32_t) 30)
#define RTDP_API_RTDB_SETVARCOMMENT_U32         ((uint32_t) 31)
#define RTDP_API_RTDB_GETVARMETADATA_U32        ((uint32_t) 32)
#define RTDP_API_RTDB_QUARANTINEVAR_U32         ((uint32_t) 33)
#define RTDP_DIAG_ERROR_STRIDE_U32              ((uint32_t) 16)

// RTDB library diagnostics combine the API and rtdb_error_t using RTDP_DIAG_ERROR_STRIDE_U32.
#define RTDP_ERR_LOCK_FAILED_U32                ((uint32_t) 100)
#define RTDP_ERR_SCHEMA_U32                     ((uint32_t) 101)
#define RTDP_ERR_BLOCKED_WRITE_U32              ((uint32_t) 102)
#define RTDP_ERR_OVERRIDE_TIMEOUT_U32           ((uint32_t) 103)
#define RTDP_ERR_MUTEX_CREATE_U32               ((uint32_t) 104)

// Stable diagnostic IDs; never reuse an assigned value.
#define ERRID_RTDB_INIT_ERRH_MODULE_ALREADY_INIT 1 // RTDP_API_INIT_U32 ERRH_MODULE_ALREADY_INIT
#define ERRID_RTDB_INIT_ERRH_POINTER_IS_NULL     2 // RTDP_API_INIT_U32 ERRH_POINTER_IS_NULL
#define ERRID_RTDB_INIT_SCHEMA                   3 // RTDP_API_INIT_U32 RTDP_ERR_SCHEMA_U32
#define ERRID_RTDB_LOCK_ERRH_MODULE_NOT_INIT     4 // RTDP_API_LOCK_U32 ERRH_MODULE_NOT_INIT
#define ERRID_RTDB_LOCK_LOCK_FAILED              5 // RTDP_API_LOCK_U32 RTDP_ERR_LOCK_FAILED_U32
#define ERRID_RTDB_WRITE_BLOCKED_WRITE           6 // RTDP_API_WRITE_U32 RTDP_ERR_BLOCKED_WRITE_U32
#define ERRID_RTDB_RUN_OVERRIDE_TIMEOUT          7 // RTDP_API_RUN_U32 RTDP_ERR_OVERRIDE_TIMEOUT_U32
#define ERRID_RTDB_INIT_MUTEX_CREATE             8 // RTDP_API_INIT_U32 RTDP_ERR_MUTEX_CREATE_U32
#define ERRID_RTDB_LIBRARY_INVALID_ERROR         9 // RTDP_API_RTDB_UNKNOWN_U32 RTDB_ERR_UNDEFINED
#define ERRID_RTDB_LIBRARY_BASE               256

#define RTDP_TI_MS_OVERRIDE_TIMEOUT_U32         ((tU32) 5000)   ///< override is released this long after the last override write
#define RTDP_TI_MS_EXTERNAL_ERR_WINDOW_U32      ((tU32) 1000)   ///< window for limiting errors caused by external access
#define RTDP_NR_EXTERNAL_ERR_PER_WINDOW_U32     ((tU32) 4)      ///< errors caused by external access reported per window

/// Result of an operation that could not take the mutex. Lies above all rtdb::rtdb_error_t values.
static_assert(rtdb::RTDB_ERR_UNDEFINED < 15, "RTDP_ERR_LOCK_FAILED has to stay within the value range of rtdb_error_t");
constexpr rtdb::rtdb_error_t RTDP_ERR_LOCK_FAILED = static_cast<rtdb::rtdb_error_t>(rtdb::RTDB_ERR_UNDEFINED + 1);

typedef enum
{
    RTDP_ORIGIN_PROGRAM = 0,    ///< access by the application
    RTDP_ORIGIN_EXTERNAL,       ///< access on behalf of an external party (DMAS); its errors are rate limited
} tRTDP_ORIGIN_E;

typedef struct
{
    tB (*lock_callback)(void);                                                  ///< takes the mutex, returns false if it could not be taken
    void (*unlock_callback)(void);                                              ///< gives the mutex
    tU32 (*crc_callback)(tU32 crc, const tU8* data_U8, tU32 length_U32);        ///< CRC32 that continues from the given crc (0 for the first call)
    tU32 (*ti_ms_readTime_callback)(void);                                      ///< free running time in ms
} tRTDP_INITDATA_STR;

/**
 * @brief Initializes the RTDB library and configures all variables of the schema. The mutex must exist
 * before this is called. Without a valid schema the module stays uninitialized and reports a critical error.
 * @param RtdpCfg callbacks
 * @return (void)
 */
void rtdp_init(tRTDP_INITDATA_STR* RtdpCfg);

/**
 * @brief Removes all variables and returns the module to its uninitialized state
 * @param void
 * @return (void)
 */
void rtdp_deinit(void);

/**
 * @brief Runnable that releases overrides whose timeout expired
 * @param void
 * @return (void)
 */
void rtdp_run_5ms(void);

tB rtdp_isInit(void);

/// Number of writes by the program that were blocked by an override since init
tU32 rtdp_getBlockedWriteCount(void);

/// Number of errors caused by external access that were not reported to the error handler because of the rate limit
tU32 rtdp_getSuppressedErrorCount(void);

/**
 * @brief Configures every variable of the schema (lib/rtdp/rtdp_config.cpp)
 * @param void
 * @return number of problems found: failed configurations, IDs configured more than once or never
 */
tU32 rtdp_configSchema(void);

// Used by the access functions below
rtdb::rtdb_error_t rtdp_lockDb(tRTDP_ORIGIN_E Origin);
rtdb::rtdb_error_t rtdp_unlockDb(rtdb::rtdb_id_t Id, rtdb::rtdb_error_t Result);
void rtdp_markOverridden(rtdb::rtdb_id_t Id);

// Access functions. Each one takes the mutex for the duration of the operation.

/// Reads one element. Returns an RTDB error, or RTDP_ERR_LOCK_FAILED if the mutex could not be taken.
template<typename T>
rtdb::rtdb_error_t rtdp_readChecked(rtdb::rtdb_id_t Id, T& Out, uint32_t Index = 0, tRTDP_ORIGIN_E Origin = RTDP_ORIGIN_PROGRAM)
{
    rtdb::rtdb_error_t err = rtdp_lockDb(Origin);
    if (rtdb::RTDB_OK == err)
    {
        err = rtdp_unlockDb(Id, rtdb::getVar<T>(Id, Out, Index));
    }
    return err;
}

/// Reads one element and returns it, or a zero value if it cannot be read
template<typename T>
T rtdp_read(rtdb::rtdb_id_t Id, uint32_t Index = 0)
{
    T value{};
    rtdp_readChecked<T>(Id, value, Index);
    return value;
}

/// Reads consecutive elements in one operation
template<typename T>
rtdb::rtdb_error_t rtdp_readArray(rtdb::rtdb_id_t Id, T* Out, uint32_t Count, uint32_t StartIndex = 0, tRTDP_ORIGIN_E Origin = RTDP_ORIGIN_PROGRAM)
{
    rtdb::rtdb_error_t err = rtdp_lockDb(Origin);
    if (rtdb::RTDB_OK == err)
    {
        err = rtdp_unlockDb(Id, rtdb::getVarArray<T>(Id, Out, Count, StartIndex));
    }
    return err;
}

/// Writes one element. A write blocked by an override is counted and reported as success.
template<typename T>
rtdb::rtdb_error_t rtdp_write(rtdb::rtdb_id_t Id, T Value, uint32_t Index = 0,
                              rtdb::rtdb_quality_t Quality = rtdb::RTDB_QUALITY_GOOD, tRTDP_ORIGIN_E Origin = RTDP_ORIGIN_PROGRAM)
{
    rtdb::rtdb_error_t err = rtdp_lockDb(Origin);
    if (rtdb::RTDB_OK == err)
    {
        err = rtdp_unlockDb(Id, rtdb::setVar<T>(Id, Value, Index, Quality));
    }
    return err;
}

/// Writes consecutive elements in one operation, all or nothing
template<typename T>
rtdb::rtdb_error_t rtdp_writeArray(rtdb::rtdb_id_t Id, const T* Values, uint32_t Count, uint32_t StartIndex = 0,
                                   rtdb::rtdb_quality_t Quality = rtdb::RTDB_QUALITY_GOOD, tRTDP_ORIGIN_E Origin = RTDP_ORIGIN_PROGRAM)
{
    rtdb::rtdb_error_t err = rtdp_lockDb(Origin);
    if (rtdb::RTDB_OK == err)
    {
        err = rtdp_unlockDb(Id, rtdb::setVarArray<T>(Id, Values, Count, StartIndex, Quality));
    }
    return err;
}

/// Overrides one element. The variable stays overridden until released or until the override timeout expires,
/// every call restarts the timeout.
template<typename T>
rtdb::rtdb_error_t rtdp_override(rtdb::rtdb_id_t Id, T Value, uint32_t Index = 0, rtdb::rtdb_quality_t Quality = rtdb::RTDB_QUALITY_GOOD)
{
    rtdb::rtdb_error_t err = rtdp_lockDb(RTDP_ORIGIN_EXTERNAL);
    if (rtdb::RTDB_OK == err)
    {
        rtdb::rtdb_var_t metadata{};
        err = rtdb::getVarMetadata(Id, metadata);
        if (rtdb::RTDB_OK == err)
        {
            const bool wasOverridden = (rtdb::RTDB_CONTROL_OVERRIDE == metadata.controlType);
            err = rtdb::setVarControl(Id, rtdb::RTDB_CONTROL_OVERRIDE);
            if (rtdb::RTDB_OK == err)
            {
                err = rtdb::overrideVar<T>(Id, Value, Index, Quality);
            }

            if (rtdb::RTDB_OK == err)
            {
                rtdp_markOverridden(Id);
            }
            else if (!wasOverridden)
            {
                rtdb::setVarControl(Id, rtdb::RTDB_CONTROL_NORMAL);    // do not leave a variable overridden by a failed request
            }
        }
        err = rtdp_unlockDb(Id, err);
    }
    return err;
}

/// Releases the override of a variable, which restores the values written by the program in the meantime
rtdb::rtdb_error_t rtdp_releaseOverride(rtdb::rtdb_id_t Id);

/// Changes the limits of a variable and clamps its current values into them
template<typename T>
rtdb::rtdb_error_t rtdp_setLimits(rtdb::rtdb_id_t Id, T Min, T Max, tRTDP_ORIGIN_E Origin = RTDP_ORIGIN_PROGRAM)
{
    rtdb::rtdb_error_t err = rtdp_lockDb(Origin);
    if (rtdb::RTDB_OK == err)
    {
        err = rtdp_unlockDb(Id, rtdb::setVarLimits<T>(Id, Min, Max));
    }
    return err;
}

rtdb::rtdb_error_t rtdp_setUnit(rtdb::rtdb_id_t Id, const char* Unit);
rtdb::rtdb_error_t rtdp_setComment(rtdb::rtdb_id_t Id, const char* StaticComment);

/// Sets the quality of a variable, e.g. when a reading goes missing
rtdb::rtdb_error_t rtdp_setQuality(rtdb::rtdb_id_t Id, rtdb::rtdb_quality_t Quality, tRTDP_ORIGIN_E Origin = RTDP_ORIGIN_PROGRAM);

/// Quality of a variable. BAD if it cannot be read.
rtdb::rtdb_quality_t rtdp_getQuality(rtdb::rtdb_id_t Id);

/// Copy of the variable's metadata (type, size, limits, unit, quality, override state ...)
rtdb::rtdb_error_t rtdp_getMetadata(rtdb::rtdb_id_t Id, rtdb::rtdb_var_t& Out, tRTDP_ORIGIN_E Origin = RTDP_ORIGIN_PROGRAM);
