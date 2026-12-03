#include "dmas.h"
#include "mdll.h"
#include <cstring>
#include <type_traits>

using namespace rtdb;

static tB dmas_s_moduleInit_tB = false;

static tDMAS_STREAMING_STR dmas_x_streams_astr[DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8];
static tDMAS_INPUTDATA_STR dmas_x_inputData_str;

// responses wait here until the main loop sends them, oldest first
static tDMAS_MESSAGEDATA_STR dmas_x_responses_astr[DMAS_NUM_OF_RESPONSES_U8];
static tU8 dmas_s_responseHead_U8 = 0;
static tU8 dmas_nr_responses_U8 = 0;

static const tU32 dmas_ti_ms_streamableTimes_aU32[DMAS_NUM_OF_STREAMABLE_TIMES] =
{
    [DMAS_STREAM_10ms] = 10,
    [DMAS_STREAM_50ms] = 50,
    [DMAS_STREAM_100ms] = 100,
    [DMAS_STREAM_500ms] = 500,
    [DMAS_STREAM_1000ms] = 1000,
    [DMAS_STREAM_5000ms] = 5000
};

// RTDB type of each DMAS value type
static const rtdb_type_t dmas_x_rtdbType_aE[DMAS_NUM_OF_TYPES] =
{
    [DMAS_TU8] = RTDB_TYPE_UINT8,
    [DMAS_TU16] = RTDB_TYPE_UINT16,
    [DMAS_TU32] = RTDB_TYPE_UINT32,
    [DMAS_TS8] = RTDB_TYPE_INT8,
    [DMAS_TS16] = RTDB_TYPE_INT16,
    [DMAS_TS32] = RTDB_TYPE_INT32,
    [DMAS_TF32] = RTDB_TYPE_FLOAT,
    [DMAS_TB] = RTDB_TYPE_BOOL,
};

static_assert(RTDB_SIZE <= 256, "Variable IDs have to fit in the byte of the DMAS protocol");

tU32 dmas_U32_ms_getStreamingTime(tDMAS_STREAMINGTIMETYPE_E StreamingTimeSelection_E)
{
    tU32 ti_ms_toReturn_U32 = dmas_ti_ms_streamableTimes_aU32[DMAS_NUM_OF_STREAMABLE_TIMES - 1];
    if (DMAS_NUM_OF_STREAMABLE_TIMES > StreamingTimeSelection_E)
    {
        ti_ms_toReturn_U32 = dmas_ti_ms_streamableTimes_aU32[StreamingTimeSelection_E];
    }
    else
    {
        errh_reportError(ERRH_ERROR_LOW, MODULE_DMAS, 0, DMAS_API_RUN_U32, ERRID_DMAS_RUN_TIME_INDEX);
    }
    return ti_ms_toReturn_U32;
}

// Values on CAN are 32 bit. Narrower types use the low bytes.
template<typename T>
static tU32 dmas_toRaw(T Value)
{
    tU32 raw_U32 = 0;
    if constexpr (std::is_same_v<T, float>)
    {
        memcpy(&raw_U32, &Value, sizeof(Value));
    }
    else if constexpr (std::is_same_v<T, tB>)
    {
        raw_U32 = Value ? 1 : 0;
    }
    else
    {
        raw_U32 = static_cast<tU32>(static_cast<std::make_unsigned_t<T>>(Value));
    }
    return raw_U32;
}

template<typename T>
static T dmas_fromRaw(tU32 Raw_U32)
{
    if constexpr (std::is_same_v<T, float>)
    {
        float value_F32 = 0.0f;
        memcpy(&value_F32, &Raw_U32, sizeof(value_F32));
        return value_F32;
    }
    else if constexpr (std::is_same_v<T, tB>)
    {
        return 0 != Raw_U32;
    }
    else
    {
        return static_cast<T>(Raw_U32);
    }
}

static tDMAS_STATUS_E dmas_statusFromRtdb(rtdb_error_t Error_E)
{
    tDMAS_STATUS_E status_E = DMAS_STATUS_INTERNAL_ERROR;
    switch (Error_E)
    {
        case RTDB_OK:
        {
            status_E = DMAS_STATUS_OK;
            break;
        }
        case RTDB_ERR_INVALID_ID:
        {
            status_E = DMAS_STATUS_INVALID_ID;
            break;
        }
        case RTDB_ERR_INDEX_OUT_OF_RANGE:
        {
            status_E = DMAS_STATUS_INVALID_INDEX;
            break;
        }
        case RTDB_ERR_TYPE_MISMATCH:
        {
            status_E = DMAS_STATUS_TYPE_MISMATCH;
            break;
        }
        case RTDB_ERR_VALUE_OUT_OF_RANGE:
        {
            status_E = DMAS_STATUS_VALUE_OUT_OF_RANGE;
            break;
        }
        case RTDB_ERR_CRC_MISMATCH:
        {
            status_E = DMAS_STATUS_CRC_ERROR;
            break;
        }
        case RTDB_ERR_VAR_NOT_CONFIGURED:
        case RTDB_ERR_MODULE_UNINITIALIZED:
        {
            status_E = DMAS_STATUS_UNAVAILABLE;
            break;
        }
        default:
        {
            if (RTDP_ERR_LOCK_FAILED == Error_E)
            {
                status_E = DMAS_STATUS_UNAVAILABLE;
            }
            break;
        }
    }
    return status_E;
}

// Calls the function with a value of the C++ type that belongs to the DMAS type
template<typename Fn>
static tDMAS_STATUS_E dmas_dispatchType(tDMAS_VARTYPE_E VarType_E, Fn Function)
{
    tDMAS_STATUS_E status_E = DMAS_STATUS_INTERNAL_ERROR;
    switch (VarType_E)
    {
        case DMAS_TU8:
        {
            status_E = Function(uint8_t{});
            break;
        }
        case DMAS_TU16:
        {
            status_E = Function(uint16_t{});
            break;
        }
        case DMAS_TU32:
        {
            status_E = Function(uint32_t{});
            break;
        }
        case DMAS_TS8:
        {
            status_E = Function(int8_t{});
            break;
        }
        case DMAS_TS16:
        {
            status_E = Function(int16_t{});
            break;
        }
        case DMAS_TS32:
        {
            status_E = Function(int32_t{});
            break;
        }
        case DMAS_TF32:
        {
            status_E = Function(float{});
            break;
        }
        case DMAS_TB:
        {
            status_E = Function(tB{});
            break;
        }
        default:
        {
            break;
        }
    }
    return status_E;
}

// Checks that the variable exists, has the type and has the element. Returns its metadata too.
static tDMAS_STATUS_E dmas_checkAddress(tU8 VarId_U8, tU16 VarIndex_U16, tDMAS_VARTYPE_E VarType_E, rtdb_var_t& Metadata)
{
    tDMAS_STATUS_E status_E = DMAS_STATUS_OK;
    if (VarType_E >= DMAS_NUM_OF_TYPES)
    {
        status_E = DMAS_STATUS_INTERNAL_ERROR;
    }
    else if (VarId_U8 >= RTDB_SIZE)
    {
        status_E = DMAS_STATUS_INVALID_ID;
    }
    else
    {
        status_E = dmas_statusFromRtdb(rtdp_getMetadata((rtdb_id_t) VarId_U8, Metadata, RTDP_ORIGIN_EXTERNAL));
        if (DMAS_STATUS_OK == status_E)
        {
            if (Metadata.type != dmas_x_rtdbType_aE[VarType_E])
            {
                status_E = DMAS_STATUS_TYPE_MISMATCH;
            }
            else if (VarIndex_U16 >= Metadata.size)
            {
                status_E = DMAS_STATUS_INVALID_INDEX;
            }
        }
    }
    return status_E;
}

template<typename T>
static tDMAS_STATUS_E dmas_readTyped(tU8 VarId_U8, tU16 VarIndex_U16, tU32& Raw_U32)
{
    T value = {};
    rtdb_error_t err = rtdp_readChecked<T>((rtdb_id_t) VarId_U8, value, VarIndex_U16, RTDP_ORIGIN_EXTERNAL);
    if (RTDB_OK == err)
    {
        Raw_U32 = dmas_toRaw<T>(value);
    }
    return dmas_statusFromRtdb(err);
}

template<typename T>
static tDMAS_STATUS_E dmas_writeTyped(tU8 VarId_U8, tU16 VarIndex_U16, tU32 Raw_U32)
{
    if constexpr (std::is_same_v<T, tB>)
    {
        if (Raw_U32 > 1)
        {
            return DMAS_STATUS_VALUE_OUT_OF_RANGE;
        }
    }
    return dmas_statusFromRtdb(rtdp_write<T>((rtdb_id_t) VarId_U8, dmas_fromRaw<T>(Raw_U32), VarIndex_U16, RTDB_QUALITY_GOOD, RTDP_ORIGIN_EXTERNAL));
}

template<typename T>
static tDMAS_STATUS_E dmas_overrideTyped(tU8 VarId_U8, tU16 VarIndex_U16, tU32 Raw_U32)
{
    if constexpr (std::is_same_v<T, tB>)
    {
        if (Raw_U32 > 1)
        {
            return DMAS_STATUS_VALUE_OUT_OF_RANGE;
        }
    }
    return dmas_statusFromRtdb(rtdp_override<T>((rtdb_id_t) VarId_U8, dmas_fromRaw<T>(Raw_U32), VarIndex_U16));
}

static tDMAS_MESSAGEDATA_STR dmas_buildFrame(tDMAS_VARTYPE_E VarType_E, tU8 VarId_U8, tU16 VarIndex_U16,
                                             tDMAS_STATUS_E Status_E, tU8 Quality_U8, tB Overridden_B, tU32 Raw_U32)
{
    tDMAS_MESSAGEDATA_STR frame_str = {};
    frame_str.isReady_U8 = true;
    frame_str.identifier_U32 = DMAS_CAN_ID_RES_BASE + VarType_E;
    frame_str.payload_U8[DMAS_BYTE_MODE_STATUS] = (tU8) ((Status_E & DMAS_RES_STATUS_MASK_U8) |
                                                         ((Quality_U8 & DMAS_RES_QUALITY_MASK_U8) << DMAS_RES_QUALITY_SHIFT_U8) |
                                                         (Overridden_B ? DMAS_RES_OVERRIDDEN_FLAG_U8 : 0));
    frame_str.payload_U8[DMAS_BYTE_VAR_ID] = VarId_U8;
    frame_str.payload_U8[DMAS_BYTE_VAR_INDEX_LO] = (VarIndex_U16 >> 0) & 0xFF;
    frame_str.payload_U8[DMAS_BYTE_VAR_INDEX_HI] = (VarIndex_U16 >> 8) & 0xFF;
    frame_str.payload_U8[DMAS_BYTE_PAYLOAD_0] = (Raw_U32 >> 0) & 0xFF;
    frame_str.payload_U8[DMAS_BYTE_PAYLOAD_1] = (Raw_U32 >> 8) & 0xFF;
    frame_str.payload_U8[DMAS_BYTE_PAYLOAD_2] = (Raw_U32 >> 16) & 0xFF;
    frame_str.payload_U8[DMAS_BYTE_PAYLOAD_3] = (Raw_U32 >> 24) & 0xFF;
    return frame_str;
}

// Frame with the current value of an element. OperationStatus_E replaces the status if the operation that is answered failed.
static tDMAS_MESSAGEDATA_STR dmas_buildReadFrame(tDMAS_VARTYPE_E VarType_E, tU8 VarId_U8, tU16 VarIndex_U16, tDMAS_STATUS_E OperationStatus_E)
{
    rtdb_var_t metadata = {};
    tU32 raw_U32 = 0;
    tDMAS_STATUS_E status_E = dmas_checkAddress(VarId_U8, VarIndex_U16, VarType_E, metadata);
    if (DMAS_STATUS_OK == status_E)
    {
        status_E = dmas_dispatchType(VarType_E, [&](auto Tag) { return dmas_readTyped<decltype(Tag)>(VarId_U8, VarIndex_U16, raw_U32); });
    }

    if (DMAS_STATUS_OK != OperationStatus_E)
    {
        status_E = OperationStatus_E;
    }
    if (DMAS_STATUS_OK != status_E)
    {
        raw_U32 = 0;
    }

    const tB known_B = (DMAS_STATUS_OK == status_E);
    return dmas_buildFrame(VarType_E, VarId_U8, VarIndex_U16, status_E,
                           known_B ? (tU8) metadata.quality : (tU8) RTDB_QUALITY_UNRELIABLE,
                           known_B && (RTDB_CONTROL_OVERRIDE == metadata.controlType), raw_U32);
}

static void dmas_queueResponse(const tDMAS_MESSAGEDATA_STR& Frame_str)
{
    if (DMAS_NUM_OF_RESPONSES_U8 <= dmas_nr_responses_U8)
    {
        errh_reportError(ERRH_WARNING, MODULE_DMAS, 0, DMAS_API_RUN_U32, ERRID_DMAS_RUN_RESPONSE_QUEUE_FULL);
    }
    else
    {
        dmas_x_responses_astr[(dmas_s_responseHead_U8 + dmas_nr_responses_U8) % DMAS_NUM_OF_RESPONSES_U8] = Frame_str;
        dmas_nr_responses_U8++;
    }
}

// Index of the stream of the element, or DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8 if it is not streamed. The complete address has to match.
static tU8 dmas_findStream(tU8 VarId_U8, tU16 VarIndex_U16, tDMAS_VARTYPE_E VarType_E)
{
    tU8 found_U8 = DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8;
    for (tU8 i_U8 = 0; i_U8 < DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8; i_U8++)
    {
        if ((DMAS_STREAM == dmas_x_streams_astr[i_U8].streaming_E) &&
            (VarId_U8 == dmas_x_streams_astr[i_U8].varId_U8) &&
            (VarIndex_U16 == dmas_x_streams_astr[i_U8].varIndex_U16) &&
            (VarType_E == dmas_x_streams_astr[i_U8].varType_E))
        {
            found_U8 = i_U8;
            break;
        }
    }
    return found_U8;
}

static tDMAS_STATUS_E dmas_startStream(const tDMAS_INPUTDATA_STR& Command_str)
{
    tDMAS_STATUS_E status_E = DMAS_STATUS_OK;
    tU8 stream_U8 = dmas_findStream(Command_str.varId_U8, Command_str.varIndex_U16, Command_str.varType_E);
    if (DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8 == stream_U8)
    {
        for (tU8 i_U8 = 0; i_U8 < DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8; i_U8++)
        {
            if (DMAS_DO_NOT_STREAM == dmas_x_streams_astr[i_U8].streaming_E)
            {
                stream_U8 = i_U8;
                break;
            }
        }
    }

    if (DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8 == stream_U8)
    {
        status_E = DMAS_STATUS_STREAM_TABLE_FULL;
        errh_reportError(ERRH_NOTIF, MODULE_DMAS, 0, DMAS_API_RUN_U32, ERRID_DMAS_RUN_STREAM_TABLE_FULL);
    }
    else
    {
        // an element that is streamed already only gets the new interval
        dmas_x_streams_astr[stream_U8].varId_U8 = Command_str.varId_U8;
        dmas_x_streams_astr[stream_U8].varIndex_U16 = Command_str.varIndex_U16;
        dmas_x_streams_astr[stream_U8].varType_E = Command_str.varType_E;
        dmas_x_streams_astr[stream_U8].ti_x_interval_E = (tDMAS_STREAMINGTIMETYPE_E) Command_str.intervalIndex_U8;
        dmas_x_streams_astr[stream_U8].ti_ms_timeCounter_U32 = 0;
        dmas_x_streams_astr[stream_U8].streaming_E = DMAS_STREAM;
    }
    return status_E;
}

static void dmas_processCommand(const tDMAS_INPUTDATA_STR& Command_str)
{
    rtdb_var_t metadata = {};
    tDMAS_STATUS_E status_E = dmas_checkAddress(Command_str.varId_U8, Command_str.varIndex_U16, Command_str.varType_E, metadata);

    switch (Command_str.mode_E)
    {
        case DMAS_MODE_READ_REQ:
        {
            if (DMAS_STATUS_OK == status_E)
            {
                status_E = dmas_startStream(Command_str);
            }
            // the response is the first sample
            dmas_queueResponse(dmas_buildReadFrame(Command_str.varType_E, Command_str.varId_U8, Command_str.varIndex_U16, status_E));
            break;
        }
        case DMAS_MODE_STOP_READ:
        {
            // stopping does not need the variable, only the stream
            tU8 stream_U8 = dmas_findStream(Command_str.varId_U8, Command_str.varIndex_U16, Command_str.varType_E);
            if (DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8 == stream_U8)
            {
                status_E = DMAS_STATUS_STREAM_NOT_FOUND;
            }
            else
            {
                dmas_x_streams_astr[stream_U8].streaming_E = DMAS_DO_NOT_STREAM;
                status_E = DMAS_STATUS_OK;
            }
            dmas_queueResponse(dmas_buildFrame(Command_str.varType_E, Command_str.varId_U8, Command_str.varIndex_U16, status_E, RTDB_QUALITY_UNRELIABLE, false, 0));
            break;
        }
        case DMAS_MODE_WRITE:
        {
            if (DMAS_STATUS_OK == status_E)
            {
                status_E = dmas_dispatchType(Command_str.varType_E, [&](auto Tag) { return dmas_writeTyped<decltype(Tag)>(Command_str.varId_U8, Command_str.varIndex_U16, Command_str.rawValue_U32); });
            }
            dmas_queueResponse(dmas_buildReadFrame(Command_str.varType_E, Command_str.varId_U8, Command_str.varIndex_U16, status_E));
            break;
        }
        case DMAS_MODE_OVERRIDE:
        {
            if (DMAS_STATUS_OK == status_E)
            {
                status_E = dmas_dispatchType(Command_str.varType_E, [&](auto Tag) { return dmas_overrideTyped<decltype(Tag)>(Command_str.varId_U8, Command_str.varIndex_U16, Command_str.rawValue_U32); });
            }
            dmas_queueResponse(dmas_buildReadFrame(Command_str.varType_E, Command_str.varId_U8, Command_str.varIndex_U16, status_E));
            break;
        }
        case DMAS_MODE_RELEASE_OVERRIDE:
        {
            if (DMAS_STATUS_OK == status_E)
            {
                status_E = dmas_statusFromRtdb(rtdp_releaseOverride((rtdb_id_t) Command_str.varId_U8));
            }
            dmas_queueResponse(dmas_buildReadFrame(Command_str.varType_E, Command_str.varId_U8, Command_str.varIndex_U16, status_E));
            break;
        }
        default:
        {
            errh_reportError(ERRH_NOTIF, MODULE_DMAS, 0, DMAS_API_RUN_U32, ERRID_DMAS_RUN_WRONG_COMMAND_TYPE);
            break;
        }
    }
}

// Module functions

static void dmas_clearState(void)
{
    for (tU8 i_U8 = 0; i_U8 < DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8; i_U8++)
    {
        dmas_x_streams_astr[i_U8] = {};
        dmas_x_streams_astr[i_U8].streaming_E = DMAS_DO_NOT_STREAM;
    }
    dmas_x_inputData_str = {};
    dmas_s_responseHead_U8 = 0;
    dmas_nr_responses_U8 = 0;
}

void dmas_init(tDMAS_INITDATA_STR* DmasCfg)
{
    if (true == dmas_s_moduleInit_tB)
    {
        errh_reportError(ERRH_NOTIF, MODULE_DMAS, 0, DMAS_API_INIT_U32, ERRID_DMAS_INIT_ERRH_MODULE_ALREADY_INIT);
    }
    else if (NULL == DmasCfg)
    {
        errh_reportError(ERRH_ERROR_CRITICAL, MODULE_DMAS, 0, DMAS_API_INIT_U32, ERRID_DMAS_INIT_ERRH_POINTER_IS_NULL);
    }
    else
    {
        dmas_s_moduleInit_tB = true;    // only init once
        dmas_clearState();
    }
}

void dmas_deinit(void)
{
    dmas_clearState();
    dmas_s_moduleInit_tB = false;
}

/**
 * @brief Runnable for DMAS module which allows for internal variable streaming and setting
 * @param void
 * @return (void)
 */
void dmas_run_5ms(void)
{
    if (true == dmas_x_inputData_str.dataReady_U8)
    {
        tDMAS_INPUTDATA_STR command_str = dmas_x_inputData_str;
        dmas_x_inputData_str.dataReady_U8 = false;
        dmas_processCommand(command_str);
    }

    // update time on streaming variables
    for (tU8 i_U8 = 0; i_U8 < DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8; i_U8++)
    {
        if (DMAS_STREAM == dmas_x_streams_astr[i_U8].streaming_E)
        {
            dmas_x_streams_astr[i_U8].ti_ms_timeCounter_U32 += DMAS_TI_MS_RUN_PERIOD_U32;
        }
    }
}

/**
 * @brief Function returns a struct containing the frame to be sent and a flag if data is valid
 * @param void
 * @return struct containing frame and send-ready flag
 */
tDMAS_MESSAGEDATA_STR dmas_getReadyData(void)
{
    tDMAS_MESSAGEDATA_STR toReturn = {};

    if (0 < dmas_nr_responses_U8)
    {
        toReturn = dmas_x_responses_astr[dmas_s_responseHead_U8];
        dmas_s_responseHead_U8 = (dmas_s_responseHead_U8 + 1) % DMAS_NUM_OF_RESPONSES_U8;
        dmas_nr_responses_U8--;
    }
    else
    {
        for (tU8 i_U8 = 0; i_U8 < DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8; i_U8++)
        {
            tDMAS_STREAMING_STR* stream_pstr = &dmas_x_streams_astr[i_U8];
            if ((DMAS_STREAM == stream_pstr->streaming_E) &&
                (stream_pstr->ti_ms_timeCounter_U32 >= dmas_U32_ms_getStreamingTime(stream_pstr->ti_x_interval_E)))
            {
                stream_pstr->ti_ms_timeCounter_U32 = 0;
                toReturn = dmas_buildReadFrame(stream_pstr->varType_E, stream_pstr->varId_U8, stream_pstr->varIndex_U16, DMAS_STATUS_OK);
                break;
            }
        }
    }
    return toReturn;
}

void dmas_canMsgParse_ev(uint8_t* DataPtr, uint32_t* MsgIdPtr)
{
    if (false == dmas_s_moduleInit_tB)
    {
        errh_reportError(ERRH_ERROR_CRITICAL, MODULE_DMAS, 0, DMAS_API_CAN_PARSE_U32, ERRID_DMAS_CAN_PARSE_ERRH_MODULE_NOT_INIT);
    }
    else
    {
        tU32 modeType_U32 = DataPtr[DMAS_BYTE_MODE_STATUS] & DMAS_CMD_MODE_MASK_U8;
        tU32 varType_U32 = *MsgIdPtr - DMAS_CAN_ID_CMD_BASE;    // an ID below the base wraps to a value that is out of bounds
        tU32 streamIntervalIndex_U32 = (DataPtr[DMAS_BYTE_MODE_STATUS] >> DMAS_CMD_INTERVAL_SHIFT_U8) & DMAS_CMD_INTERVAL_MASK_U8;

        if (DMAS_NUM_OF_MODES <= modeType_U32)
        {
            errh_reportError(ERRH_ERROR_LOW, MODULE_DMAS, 0, DMAS_API_CAN_PARSE_U32, ERRID_DMAS_CAN_PARSE_MODE_OUT_OF_BOUNDS);
        }
        else if (DMAS_NUM_OF_TYPES <= varType_U32)
        {
            errh_reportError(ERRH_ERROR_LOW, MODULE_DMAS, 0, DMAS_API_CAN_PARSE_U32, ERRID_DMAS_CAN_PARSE_VAR_TYPE_OUT_OF_BOUNDS);
        }
        else if ((DMAS_NUM_OF_STREAMABLE_TIMES <= streamIntervalIndex_U32) && (DMAS_MODE_READ_REQ == modeType_U32))
        {
            errh_reportError(ERRH_ERROR_LOW, MODULE_DMAS, 0, DMAS_API_CAN_PARSE_U32, ERRID_DMAS_CAN_PARSE_TIME_INDEX);
        }
        else
        {
            if (true == dmas_x_inputData_str.dataReady_U8)
            {
                errh_reportError(ERRH_WARNING, MODULE_DMAS, 0, DMAS_API_CAN_PARSE_U32, ERRID_DMAS_CAN_PARSE_DATA_OVERWRITE);
            }

            dmas_x_inputData_str.mode_E = (tDMAS_MODETYPE_E) modeType_U32;
            dmas_x_inputData_str.varType_E = (tDMAS_VARTYPE_E) varType_U32;
            dmas_x_inputData_str.varId_U8 = DataPtr[DMAS_BYTE_VAR_ID];
            dmas_x_inputData_str.varIndex_U16 = (tU16) (((tU16) DataPtr[DMAS_BYTE_VAR_INDEX_HI] << 8) | DataPtr[DMAS_BYTE_VAR_INDEX_LO]);
            dmas_x_inputData_str.rawValue_U32 = ((tU32) DataPtr[DMAS_BYTE_PAYLOAD_3] << 24) |
                                                ((tU32) DataPtr[DMAS_BYTE_PAYLOAD_2] << 16) |
                                                ((tU32) DataPtr[DMAS_BYTE_PAYLOAD_1] << 8) |
                                                ((tU32) DataPtr[DMAS_BYTE_PAYLOAD_0] << 0);
            dmas_x_inputData_str.intervalIndex_U8 = (tU8) streamIntervalIndex_U32;
            dmas_x_inputData_str.dataReady_U8 = true;
        }
    }
}
