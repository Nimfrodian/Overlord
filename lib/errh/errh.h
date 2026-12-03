/*
*
*   Error handling module
*
*/
#pragma once

#include "stdint.h"
#include "vars.h"

#define ERRH_API_INIT_U32                       ((uint32_t) 1)
#define ERRH_API_READ_ERROR_U32                 ((uint32_t) 2)
#define ERRH_API_CAN_COMPOSE_U32                ((uint32_t) 3)

#define ERRH_ERR_READ_INDEX_OUT_OF_BOUNDS_U32   ((uint32_t) 1)
#define ERRH_ERR_ACCESS_NULL_PTR_U32            ((uint32_t) 2)

// Stable diagnostic IDs; never reuse an assigned value.
#define ERRID_ERRH_READ_ERROR_READ_INDEX_OUT_OF_BOUNDS 1 // ERRH_API_READ_ERROR_U32 ERRH_ERR_READ_INDEX_OUT_OF_BOUNDS_U32
#define ERRID_ERRH_INIT_ERRH_MODULE_ALREADY_INIT       2 // ERRH_API_INIT_U32 ERRH_MODULE_ALREADY_INIT
#define ERRID_ERRH_INIT_NULL_CONFIG                    3 // ERRH_API_INIT_U32 ERRH_POINTER_IS_NULL
#define ERRID_ERRH_CAN_INVALID_EVENT               65533 // ERRH_API_CAN_COMPOSE_U32 CAN_INVALID_EVENT
#define ERRID_ERRH_CAN_QUEUE_OVERFLOW              65534 // ERRH_API_CAN_COMPOSE_U32 CAN_QUEUE_OVERFLOW

#define ERRH_CAN_ID_U32                          ((uint32_t) 0x60)
#define ERRH_CAN_QUEUE_CAPACITY_U32              ((uint32_t) 64)


#define ERRH_NR_ERROR_BUFFER_SIZE_U32 ((uint32_t) 64)   ///< number of spots for errors. First come first served. Should be large enough for all errors

#define ERRH_INTERNAL_CALLBACK ((uint32_t) 0)

typedef enum
{
    ERRH_ERRORTYPE_UNDEF,           ///< shall not be used
    ERRH_ERROR_CRITICAL,        ///< System will stop to prevent further damage
    ERRH_ERROR_HIGH,            ///< System will take corrective action and apply limitations to prevent damage
    ERRH_ERROR_LOW,             ///< System will apply limitations to prevent damage
    ERRH_WARNING,               ///< System will notify other systems and/or user of a warning
    ERRH_NOTIF,                 ///< System will only take notice of unwanted behaviour

    ERRH_COUNT
} tERRH_ERRORTYPE_E;

typedef enum
{
    ERRH_COMMONERRORTYPE_UNDEF = 0,
    ERRH_MODULE_NOT_INIT,
    ERRH_MODULE_ALREADY_INIT,
    ERRH_POINTER_IS_NULL,
} tERRH_COMMONERROR_E;

typedef struct
{
    uint32_t moduleId;                  ///< ID of the module from which error is called
    uint32_t instanceId;                ///< ID of the instance
    uint32_t apiId;                     ///< ID of the API (function) in which error is triggered
    uint32_t errorId;                   ///< ID of the error triggered
    tERRH_ERRORTYPE_E errorLvl : 8;     ///< Level of severity
    tVARS_TIMEDATA_STR ti_globalTime;   ///< Actual world time at error event
    int64_t ti_us_timestamp;            ///< timestamp of error in us from program start
    uint8_t count_U8;                   ///< number of times this error has been triggered. Caps at 255
} tERRH_ERRORDATA_STR;

typedef struct
{
    uint8_t moduleId_U8;
    uint8_t severity_U8;
    uint16_t errorId_U16;
    uint32_t instanceId_U32;
} tERRH_CANEVENT_STR;

typedef struct
{
    int64_t (*ti_us_readSystemTimeCallback_S64)(void);
    tVARS_TIMEDATA_STR (*ti_readCurrentGlobalTimeCallback_S64)(void);
    void (*reportErrorCallback)(tERRH_ERRORTYPE_E ErrorLvl, uint32_t ModuleId, uint32_t InstanceId, uint32_t ApiId, uint32_t ErrorId);
} tERRH_INITDATA_STR;

/**
 * @brief Function initializes error handling module
 * @param void
 * @return (void)
 */
void errh_init(tERRH_INITDATA_STR* ErrhCfg);

/**
 * @brief Function de-initializes error handling module
 * @param void
 * @return (void)
 */
void errh_deinit(void);

/**
 * @brief Function for error reporting
 * @param errorLvl Level of severity for given error
 * @param moduleId module ID as defined in its header file
 * @param instanceId instance ID
 * @param apiId API ID, to distinguish function in which it is triggered
 * @param errorId Specific ID of the error
 * @return (void)
 */
void errh_reportError(tERRH_ERRORTYPE_E ErrorLvl, uint32_t ModuleId, uint32_t InstanceId, uint32_t ApiId, uint32_t ErrorId);

/**
 * @brief Function returns the error data of error index. Used for iterating
 * @param ErrorIndx index of the error to be read from error buffer
 * @return error data for indexed error
 */
tERRH_ERRORDATA_STR errh_readError(uint32_t ErrorIndx);

/**
 * @brief Function returns the number of (unique) reported errors
 * @param void
 * @return number of (unique) reported errors
 */
uint32_t errh_readReportedErrorCount(void);

/**
 * @brief Highest warning or error reported since boot, or ERRH_NOTIF if none.
 * Clearing the error history does not reset this latch.
 */
tERRH_ERRORTYPE_E errh_readLatchedSeverity(void);

/**
 * @brief Function clears error counting
 * @param
 * @return (void)
 */
void errh_clearErrorCount(void);

/// Single CAN consumer: pop exactly the event last peeked, only after the driver accepts it.
/// Loss notifications can be interleaved with queued occurrences.
tB errh_canPeek(tERRH_CANEVENT_STR& Event_str);
void errh_canPop(const tERRH_CANEVENT_STR& Event_str);