#pragma once

#include "mbcm_modbus.h"

constexpr tU32 MBCM_RELAY_MIN_TIMEOUT_MS_U32 = 10;
constexpr tU32 MBCM_RELAY_MAX_TIMEOUT_MS_U32 = 20;
constexpr tU32 MBCM_RELAY_RESPONSE_BOUND_MS_U32 = 100;
constexpr tU32 MBCM_RELAY_MAX_RETRY_MS_U32 = 5000;
constexpr tS64 MBCM_RELAY_DISCOVERY_END_US_S64 = 3000000;
constexpr tU32 MBCM_RELAY_RESPONSE_BUFFER_SIZE_U32 = MBCM_MODBUS_RESPONSE_BUFFER_SIZE_U32;
using tMBCM_RELAYRESPONSE_E = tMBCM_RESPONSE_E;
constexpr tMBCM_RESPONSE_E MBCM_RELAY_RESPONSE_PENDING = MBCM_RESPONSE_PENDING;
constexpr tMBCM_RESPONSE_E MBCM_RELAY_RESPONSE_VALID = MBCM_RESPONSE_VALID;
constexpr tMBCM_RESPONSE_E MBCM_RELAY_RESPONSE_EXCEPTION = MBCM_RESPONSE_EXCEPTION;

struct tMBCM_RELAYBOARD_STR
{
    tU8 state_U8 = 0;
    tB known_B = false;
    tB seen_B = false;
    tU32 timeoutMs_U32 = MBCM_RELAY_MIN_TIMEOUT_MS_U32;
    tU32 retryMs_U32 = 0;
    tS64 retryAtUs_S64 = 0;

    void failed(tS64 nowUs_S64)
    {
        known_B = false;
        timeoutMs_U32 = (timeoutMs_U32 < MBCM_RELAY_MAX_TIMEOUT_MS_U32 / 2) ? timeoutMs_U32 * 2 : MBCM_RELAY_MAX_TIMEOUT_MS_U32;
        retryMs_U32 = (retryMs_U32 == 0) ? 250 : ((retryMs_U32 < MBCM_RELAY_MAX_RETRY_MS_U32 / 2) ? retryMs_U32 * 2 : MBCM_RELAY_MAX_RETRY_MS_U32);
        retryAtUs_S64 = nowUs_S64 + static_cast<tS64>(retryMs_U32) * 1000;
    }

    void succeeded(tU32 elapsedMs_U32)
    {
        seen_B = true;
        tU32 nextMs_U32 = timeoutMs_U32 / 2;
        if (nextMs_U32 < MBCM_RELAY_MIN_TIMEOUT_MS_U32) nextMs_U32 = MBCM_RELAY_MIN_TIMEOUT_MS_U32;
        if (nextMs_U32 < elapsedMs_U32 * 2) nextMs_U32 = elapsedMs_U32 * 2;
        timeoutMs_U32 = (nextMs_U32 < MBCM_RELAY_MAX_TIMEOUT_MS_U32) ? nextMs_U32 : MBCM_RELAY_MAX_TIMEOUT_MS_U32;
        retryMs_U32 = 0;
        retryAtUs_S64 = 0;
    }

    tB shouldPoll(tS64 nowUs_S64) const
    {
        return nowUs_S64 >= retryAtUs_S64 && (seen_B || nowUs_S64 < MBCM_RELAY_DISCOVERY_END_US_S64);
    }
};

inline tB mbcm_relayResponseValid(tU8* frame_pU8, tU32 length_U32, tU8 address_U8, tU8 function_U8)
{
    const tU32 expectedLength_U32 = (function_U8 == 0x01) ? 6 : 8;
    if (length_U32 != expectedLength_U32 || frame_pU8[0] != address_U8 || frame_pU8[1] != function_U8)
    {
        return false;
    }
    if (function_U8 == 0x01)
    {
        if (frame_pU8[2] != 1) return false;
    }
    else if (frame_pU8[2] != 0 || frame_pU8[3] != 0 || frame_pU8[4] != 0 || frame_pU8[5] != 8)
    {
        return false;
    }
    return mbcm_responseCrcValid(frame_pU8, length_U32);
}

inline tMBCM_RELAYRESPONSE_E mbcm_relayResponseAppend(
    tU8 (&buffer_aU8)[MBCM_RELAY_RESPONSE_BUFFER_SIZE_U32], tU32& length_U32,
    const tU8* incoming_pU8, tU32 incomingLength_U32, tU8 address_U8, tU8 function_U8)
{
    return mbcm_responseAppend(buffer_aU8, length_U32, incoming_pU8, incomingLength_U32,
                               address_U8, function_U8, (function_U8 == 0x01) ? 6 : 8,
                               mbcm_relayResponseValid);
}
