#pragma once

#include "vars.h"
#include "crcm.h"
#include <cstring>

constexpr tU32 MBCM_MODBUS_RESPONSE_BUFFER_SIZE_U32 = 32;

enum tMBCM_RESPONSE_E
{
    MBCM_RESPONSE_PENDING,
    MBCM_RESPONSE_VALID,
    MBCM_RESPONSE_EXCEPTION,
};

inline tB mbcm_responseCrcValid(tU8* frame_pU8, tU32 length_U32)
{
    const tU16 crc_U16 = crcm_CRC16_Modbus(frame_pU8, length_U32 - 2);
    return frame_pU8[length_U32 - 2] == (crc_U16 >> 8) && frame_pU8[length_U32 - 1] == (crc_U16 & 0xFF);
}

template<typename TValidator>
inline tMBCM_RESPONSE_E mbcm_responseAppend(
    tU8 (&buffer_aU8)[MBCM_MODBUS_RESPONSE_BUFFER_SIZE_U32], tU32& length_U32,
    const tU8* incoming_pU8, tU32 incomingLength_U32, tU8 address_U8, tU8 function_U8,
    tU32 expected_U32, TValidator validator)
{
    for (tU32 i_U32 = 0; i_U32 < incomingLength_U32; i_U32++)
    {
        if (length_U32 == sizeof(buffer_aU8))
        {
            std::memmove(buffer_aU8, buffer_aU8 + 1, --length_U32);
        }
        buffer_aU8[length_U32++] = incoming_pU8[i_U32];

        if (length_U32 >= expected_U32)
        {
            tU8* candidate_pU8 = buffer_aU8 + length_U32 - expected_U32;
            if (validator(candidate_pU8, expected_U32, address_U8, function_U8))
            {
                std::memmove(buffer_aU8, candidate_pU8, expected_U32);
                length_U32 = expected_U32;
                return MBCM_RESPONSE_VALID;
            }
        }
        if (length_U32 >= 5)
        {
            tU8* candidate_pU8 = buffer_aU8 + length_U32 - 5;
            if (candidate_pU8[0] == address_U8 && candidate_pU8[1] == (function_U8 | 0x80) &&
                mbcm_responseCrcValid(candidate_pU8, 5))
            {
                std::memmove(buffer_aU8, candidate_pU8, 5);
                length_U32 = 5;
                return MBCM_RESPONSE_EXCEPTION;
            }
        }
    }
    return MBCM_RESPONSE_PENDING;
}
