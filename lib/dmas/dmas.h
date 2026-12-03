/*
 * Direct Memory Access Server module
 * Gives an external party on CAN access to the Real Time Database (RTDB): it can stream, write and override variables.
 * Supports streaming of up to 'DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8' elements.
 *
 * Protocol: CAN frames of 8 bytes, multi-byte values are little endian.
 * other/CAN_database.dbc describes it and is generated from include/rtdb_vars.h (scripts/dbc_gen.py).
 *
 * Command, host to device, CAN ID DMAS_CAN_ID_CMD_BASE + value type (tDMAS_VARTYPE_E)
 *   byte 0      bits 0-2 mode (tDMAS_MODETYPE_E), bits 3-5 streaming interval (tDMAS_STREAMINGTIMETYPE_E) for READ_REQ
 *   byte 1      variable ID (rtdb::rtdb_id_t)
 *   byte 2-3    element index, 0 for variables that are not arrays
 *   byte 4-7    value for WRITE and OVERRIDE. Types narrower than 32 bit use the low bytes and ignore the rest.
 *               Floats are the IEEE 754 bits, booleans are 0 or 1.
 *
 * Response, device to host, CAN ID DMAS_CAN_ID_RES_BASE + value type
 * Sent for every command and for every streamed element when its interval has elapsed.
 *   byte 0      bits 0-3 status (tDMAS_STATUS_E), bits 4-5 quality (rtdb::rtdb_quality_t), bit 6 overridden
 *   byte 1-3    variable ID and element index as in the command
 *   byte 4-7    current value, 0 if the status is not OK
 *
 * Mode behavior
 *   READ_REQ            starts streaming the element, or changes the interval if it is already streamed
 *   STOP_READ           stops streaming the element
 *   WRITE               writes the value like the program would. It is not applied to an overridden variable.
 *   OVERRIDE            overrides the variable and writes the value. Repeat it within RTDP_TI_MS_OVERRIDE_TIMEOUT_U32
 *                       (5 s) to keep the override, the variable is released automatically after that.
 *   RELEASE_OVERRIDE    releases the override of the variable
 * Values outside the limits of the variable are refused with status VALUE_OUT_OF_RANGE.
 */

#pragma once
#include "rtdp.h"

#define DMAS_API_INIT_U32                       ((tU32) 1)
#define DMAS_API_RUN_U32                        ((tU32) 2)
#define DMAS_API_REQREADYDATA_U32               ((tU32) 3)
#define DMAS_API_CAN_PARSE_U32                  ((tU32) 4)

#define DMAS_ERR_WRONG_COMMAND_TYPE_U32         ((tU32) 1)
#define DMAS_ERR_STREAM_TABLE_FULL_U32          ((tU32) 2)
#define DMAS_ERR_RESPONSE_QUEUE_FULL_U32        ((tU32) 3)
#define DMAS_ERR_DATA_OVERWRITE_U32             ((tU32) 4)
#define DMAS_ERR_MODE_OUT_OF_BOUNDS_U32         ((tU32) 5)
#define DMAS_ERR_VAR_TYPE_OUT_OF_BOUNDS_U32     ((tU32) 6)
#define DMAS_ERR_TIME_INDEX                     ((tU32) 7)

// Stable diagnostic IDs; never reuse an assigned value.
#define ERRID_DMAS_RUN_TIME_INDEX                   1 // DMAS_API_RUN_U32 DMAS_ERR_TIME_INDEX
#define ERRID_DMAS_RUN_RESPONSE_QUEUE_FULL          2 // DMAS_API_RUN_U32 DMAS_ERR_RESPONSE_QUEUE_FULL_U32
#define ERRID_DMAS_RUN_STREAM_TABLE_FULL            3 // DMAS_API_RUN_U32 DMAS_ERR_STREAM_TABLE_FULL_U32
#define ERRID_DMAS_RUN_WRONG_COMMAND_TYPE           4 // DMAS_API_RUN_U32 DMAS_ERR_WRONG_COMMAND_TYPE_U32
#define ERRID_DMAS_INIT_ERRH_MODULE_ALREADY_INIT    5 // DMAS_API_INIT_U32 ERRH_MODULE_ALREADY_INIT
#define ERRID_DMAS_INIT_ERRH_POINTER_IS_NULL        6 // DMAS_API_INIT_U32 ERRH_POINTER_IS_NULL
#define ERRID_DMAS_CAN_PARSE_ERRH_MODULE_NOT_INIT   7 // DMAS_API_CAN_PARSE_U32 ERRH_MODULE_NOT_INIT
#define ERRID_DMAS_CAN_PARSE_MODE_OUT_OF_BOUNDS     8 // DMAS_API_CAN_PARSE_U32 DMAS_ERR_MODE_OUT_OF_BOUNDS_U32
#define ERRID_DMAS_CAN_PARSE_VAR_TYPE_OUT_OF_BOUNDS 9 // DMAS_API_CAN_PARSE_U32 DMAS_ERR_VAR_TYPE_OUT_OF_BOUNDS_U32
#define ERRID_DMAS_CAN_PARSE_TIME_INDEX            10 // DMAS_API_CAN_PARSE_U32 DMAS_ERR_TIME_INDEX
#define ERRID_DMAS_CAN_PARSE_DATA_OVERWRITE        11 // DMAS_API_CAN_PARSE_U32 DMAS_ERR_DATA_OVERWRITE_U32

#define DMAS_CAN_ID_CMD_BASE                    ((tU32) 0x10)   ///< command CAN ID of the first value type
#define DMAS_CAN_ID_RES_BASE                    ((tU32) 0x20)   ///< response CAN ID of the first value type

#define DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8      ((tU8) 16)
#define DMAS_NUM_OF_RESPONSES_U8                ((tU8) 8)       ///< responses that can wait to be sent
#define DMAS_TI_MS_RUN_PERIOD_U32               ((tU32) 5)      ///< time between dmas_run_5ms calls

typedef enum
{
    DMAS_MODE_READ_REQ = 0,         ///< Request to stream an element
    DMAS_MODE_STOP_READ,            ///< Request to stop streaming an element
    DMAS_MODE_WRITE,                ///< Request to one-time write to an element
    DMAS_MODE_OVERRIDE,             ///< Request to override an element, preventing the program from updating it
    DMAS_MODE_RELEASE_OVERRIDE,     ///< Request to release the override to let the program take over

    DMAS_NUM_OF_MODES,
} tDMAS_MODETYPE_E;

typedef enum
{
    DMAS_TU8 = 0,
    DMAS_TU16,
    DMAS_TU32,

    DMAS_TS8,
    DMAS_TS16,
    DMAS_TS32,

    DMAS_TF32,
    DMAS_TB,

    DMAS_NUM_OF_TYPES,
} tDMAS_VARTYPE_E;

typedef enum
{
    DMAS_STATUS_OK = 0,
    DMAS_STATUS_INVALID_ID,         ///< variable ID is not in the schema
    DMAS_STATUS_INVALID_INDEX,      ///< element index is outside the variable
    DMAS_STATUS_TYPE_MISMATCH,      ///< value type does not match the type of the variable
    DMAS_STATUS_VALUE_OUT_OF_RANGE, ///< value is outside the limits of the variable
    DMAS_STATUS_CRC_ERROR,          ///< the variable is corrupted
    DMAS_STATUS_UNAVAILABLE,        ///< the variable is not configured or the database is busy or not initialized
    DMAS_STATUS_STREAM_TABLE_FULL,  ///< no room for another stream
    DMAS_STATUS_STREAM_NOT_FOUND,   ///< the element is not streamed
    DMAS_STATUS_INTERNAL_ERROR,
} tDMAS_STATUS_E;

enum
{
    DMAS_BYTE_MODE_STATUS = 0,      ///< command: mode and streaming interval, response: status, quality and override flag
    DMAS_BYTE_VAR_ID = 1,
    DMAS_BYTE_VAR_INDEX_LO = 2,
    DMAS_BYTE_VAR_INDEX_HI = 3,
    DMAS_BYTE_PAYLOAD_0 = 4,
    DMAS_BYTE_PAYLOAD_1,
    DMAS_BYTE_PAYLOAD_2,
    DMAS_BYTE_PAYLOAD_3,
};

#define DMAS_CMD_MODE_MASK_U8                   ((tU8) 0x07)
#define DMAS_CMD_INTERVAL_SHIFT_U8              ((tU8) 3)
#define DMAS_CMD_INTERVAL_MASK_U8               ((tU8) 0x07)

#define DMAS_RES_STATUS_MASK_U8                 ((tU8) 0x0F)
#define DMAS_RES_QUALITY_SHIFT_U8               ((tU8) 4)
#define DMAS_RES_QUALITY_MASK_U8                ((tU8) 0x03)
#define DMAS_RES_OVERRIDDEN_FLAG_U8             ((tU8) 0x40)

typedef struct
{
} tDMAS_INITDATA_STR;

typedef struct
{
    tDMAS_MODETYPE_E mode_E;        ///< requested mode
    tDMAS_VARTYPE_E varType_E;      ///< value type
    tU8 varId_U8;                   ///< variable ID
    tU16 varIndex_U16;              ///< element index
    tU32 rawValue_U32;              ///< value as received
    tU8 intervalIndex_U8;           ///< streaming interval for READ_REQ
    tU8 dataReady_U8;               ///< new command is ready to be processed flag
} tDMAS_INPUTDATA_STR;

typedef enum
{
    DMAS_DO_NOT_STREAM = 0,
    DMAS_STREAM
} tDMAS_STREAMINGSTATETYPE_E;

typedef enum
{
    DMAS_STREAM_10ms = 0,
    DMAS_STREAM_50ms,
    DMAS_STREAM_100ms,
    DMAS_STREAM_500ms,
    DMAS_STREAM_1000ms,
    DMAS_STREAM_5000ms,
    DMAS_NUM_OF_STREAMABLE_TIMES,
} tDMAS_STREAMINGTIMETYPE_E;

typedef struct
{
    tU8 varId_U8;                                   ///< variable ID as defined in rtdb_vars.h
    tU16 varIndex_U16;                              ///< element index
    tDMAS_VARTYPE_E varType_E;                      ///< value type
    tDMAS_STREAMINGTIMETYPE_E ti_x_interval_E;      ///< streaming interval
    tU32 ti_ms_timeCounter_U32;                     ///< time since last send
    tDMAS_STREAMINGSTATETYPE_E streaming_E;         ///< streaming state
} tDMAS_STREAMING_STR;

typedef struct
{
    tU8 isReady_U8;         ///< true if data is ready, false if nothing to send
    tU32 identifier_U32;    ///< CAN ID
    tU8 payload_U8[8];      ///< raw CAN payload
} tDMAS_MESSAGEDATA_STR;

void dmas_init(tDMAS_INITDATA_STR* dmasCfg);

/// Returns the module to its uninitialized state and forgets commands, streams and responses
void dmas_deinit(void);

/**
 * @brief Processes a received command and ages the streams
 * @param void
 * @return (void)
 */
void dmas_run_5ms(void);

/**
 * @brief Event for a received command frame. The command is checked and processed by dmas_run_5ms.
 * @param DataPtr the 8 bytes of the frame
 * @param MsgIdPtr CAN ID of the frame
 * @return (void)
 */
void dmas_canMsgParse_ev(uint8_t* DataPtr, uint32_t* MsgIdPtr);

/**
 * @brief Returns the next frame to send: responses first, then streamed elements that are due.
 * @param void
 * @return frame and a flag if there is one
 */
tDMAS_MESSAGEDATA_STR dmas_getReadyData(void);

/// Time in ms of a streaming interval
tU32 dmas_U32_ms_getStreamingTime(tDMAS_STREAMINGTIMETYPE_E StreamingTimeSelection_E);
