#pragma once

#include "mbcm_modbus.h"

constexpr tU32 MBCM_METER_RESPONSE_LENGTH_U32 = 9;
constexpr tU32 MBCM_METER_MIN_TIMEOUT_MS_U32 = 25;
constexpr tU32 MBCM_METER_MAX_TIMEOUT_MS_U32 = 100;
constexpr tU32 MBCM_METER_RESPONSE_BOUND_MS_U32 = 100;
constexpr tU32 MBCM_METER_MAX_RETRY_MS_U32 = 5000;
constexpr tU32 MBCM_METER_READING_COUNT_U32 = 21;
constexpr tU32 MBCM_METER_ALL_READINGS_U32 = (1U << MBCM_METER_READING_COUNT_U32) - 1;
constexpr tU32 MBCM_METER_PAIR_COUNT_U32 = (MBCM_METER_READING_COUNT_U32 + 1) / 2;

struct tMBCM_METER_STR
{
    tB seen_B = false;
    tU8 nextReading_U8 = 0;
    tU32 readingsMask_U32 = 0;
    tU32 canFreshMask_U32 = 0;
    tF32 canReadings_aF32[MBCM_METER_READING_COUNT_U32] = {};
    tU32 timeoutMs_U32 = MBCM_METER_MAX_TIMEOUT_MS_U32;
    tU32 retryMs_U32 = 0;
    tS64 retryAtUs_S64 = 0;

    void failed(tS64 nowUs_S64)
    {
        readingsMask_U32 = 0;
        canFreshMask_U32 = 0;
        timeoutMs_U32 = (timeoutMs_U32 < MBCM_METER_MAX_TIMEOUT_MS_U32 / 2) ? timeoutMs_U32 * 2 : MBCM_METER_MAX_TIMEOUT_MS_U32;
        retryMs_U32 = (retryMs_U32 == 0) ? 250 : ((retryMs_U32 < MBCM_METER_MAX_RETRY_MS_U32 / 2) ? retryMs_U32 * 2 : MBCM_METER_MAX_RETRY_MS_U32);
        retryAtUs_S64 = nowUs_S64 + static_cast<tS64>(retryMs_U32) * 1000;
    }

    void succeeded(tU32 elapsedMs_U32)
    {
        seen_B = true;
        tU32 nextMs_U32 = timeoutMs_U32 / 2;
        if (nextMs_U32 < MBCM_METER_MIN_TIMEOUT_MS_U32) nextMs_U32 = MBCM_METER_MIN_TIMEOUT_MS_U32;
        if (nextMs_U32 < elapsedMs_U32 * 2) nextMs_U32 = elapsedMs_U32 * 2;
        timeoutMs_U32 = (nextMs_U32 < MBCM_METER_MAX_TIMEOUT_MS_U32) ? nextMs_U32 : MBCM_METER_MAX_TIMEOUT_MS_U32;
        retryMs_U32 = 0;
        retryAtUs_S64 = 0;
    }

    void advanceReading()
    {
        nextReading_U8 = (nextReading_U8 + 1) % MBCM_METER_READING_COUNT_U32;
    }

    void updateCanReading(tU8 index_U8, tF32 value_F32)
    {
        canReadings_aF32[index_U8] = value_F32;
        canFreshMask_U32 |= 1U << index_U8;
    }

    tU32 canPairMask(tU8 pair_U8) const
    {
        const tU8 first_U8 = pair_U8 * 2;
        return (first_U8 + 1 < MBCM_METER_READING_COUNT_U32) ? (3U << first_U8) : (1U << first_U8);
    }

    tB canPairReady(tU8 pair_U8) const
    {
        const tU32 mask_U32 = canPairMask(pair_U8);
        return (canFreshMask_U32 & mask_U32) == mask_U32;
    }

    template<typename Queue>
    tB queueCanPairs(tU8 meter_U8, Queue queue)
    {
        for (tU8 pair_U8 = 0; pair_U8 < MBCM_METER_PAIR_COUNT_U32; pair_U8++)
        {
            if (!canPairReady(pair_U8)) continue;
            const tU8 first_U8 = pair_U8 * 2;
            const tF32 second_F32 = (first_U8 + 1 < MBCM_METER_READING_COUNT_U32) ?
                                    canReadings_aF32[first_U8 + 1] : 0.0f;
            if (!queue(meter_U8, pair_U8, canReadings_aF32[first_U8], second_F32)) return false;
            canFreshMask_U32 &= ~canPairMask(pair_U8);
        }
        return true;
    }
};

inline tB mbcm_meterSelect(const tMBCM_METER_STR* meters_pstr, tU8 count_U8, tU8 discoveryNext_U8,
                          tU8 nextMeter_U8, tS64 nowUs_S64, tU8& selected_U8)
{
    if (discoveryNext_U8 < count_U8)
    {
        selected_U8 = discoveryNext_U8;
        return true;
    }
    for (tU8 offset_U8 = 0; offset_U8 < count_U8; offset_U8++)
    {
        const tU8 index_U8 = (nextMeter_U8 + offset_U8) % count_U8;
        if (meters_pstr[index_U8].seen_B && nowUs_S64 >= meters_pstr[index_U8].retryAtUs_S64)
        {
            selected_U8 = index_U8;
            return true;
        }
    }
    return false;
}

inline tB mbcm_meterResponseValid(tU8* frame_pU8, tU32 length_U32, tU8 address_U8, tU8 function_U8)
{
    return length_U32 == MBCM_METER_RESPONSE_LENGTH_U32 && frame_pU8[0] == address_U8 &&
           function_U8 == 0x04 && frame_pU8[1] == function_U8 && frame_pU8[2] == 4 &&
           mbcm_responseCrcValid(frame_pU8, length_U32);
}

inline tF32 mbcm_meterResponseValue(const tU8* frame_pU8)
{
    static_assert(sizeof(tF32) == sizeof(tU32), "Meter values require 32-bit floats");
    const tU32 bits_U32 = (static_cast<tU32>(frame_pU8[3]) << 24) |
                          (static_cast<tU32>(frame_pU8[4]) << 16) |
                          (static_cast<tU32>(frame_pU8[5]) << 8) | frame_pU8[6];
    tF32 value_F32;
    std::memcpy(&value_F32, &bits_U32, sizeof(value_F32));
    return value_F32;
}
