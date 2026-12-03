#include "mbcm.h"
#include "rtdp.h"
#include "tmra.h"
#include "pina.h"
#include "crcm.h"
#include "nvsm.h"
#include "mdll.h"
#include "rtos_delay.h"
#include "mbcm_relay.h"
#include "mbcm_meter.h"
#include "canm.h"
#include "esp_timer.h"
#include <cmath>
#include <cstring>

using namespace rtdb;

static_assert(MBCM_MAX_RELAY_BOARDS_U32 == RTDB_MBCM_X_ACTUALRELAYSTATES_SIZE, "Relay boards of MBCM and the RTDB schema must match");
static_assert(MBCM_MAX_RELAY_BOARDS_U32 == RTDB_MBCM_X_DESIREDRELAYSTATES_SIZE, "Relay boards of MBCM and the RTDB schema must match");
static_assert(MBCM_MAX_RELAY_BOARDS_U32 * 8 == RTDB_CANM_S_RXRELAYINVERTREQ_SIZE, "Relay invert requests of MBCM and the RTDB schema must match");
static_assert(MBCM_MAX_PWR_METERS_U32 == RTDB_MBCM_SDM120M_METER_COUNT, "Power meters of MBCM and the RTDB schema must match");
static_assert(SDM120M_NUM_OF_READ == RTDB_MBCM_X_SDM120MREADINGS_0_SIZE, "SDM120M reads and the RTDB schema must match");
static_assert(SDM120M_NUM_OF_READ == MBCM_METER_READING_COUNT_U32, "Meter polling and RTDB reading counts must match");

#define MBCM_TI_US_FALLBACK_TASK_PERIOD_RELAY_U32       ((tU32) 2000)   ///< used if the period cannot be read from RTDB
#define MBCM_TI_US_FALLBACK_TASK_PERIOD_PWRMETER_U32    ((tU32) 50000)  ///< used if the period cannot be read from RTDB
#define MBCM_NR_RELAY_BOARDS_FOLLOWING_GPIO_U32         ((tU32) 4)      ///< relay boards 0-3 follow the GPIO inputs, the others are set by CAN only

static tB mbcm_s_moduleInit_tB = false;

// An unreadable or zero period would make the task spin, so fall back to a safe one
static tU32 mbcm_ti_us_readTaskPeriod(rtdb_id_t Id, tU32 Fallback_U32)
{
    tU32 period_U32 = 0;
    if ((RTDB_OK != rtdp_readChecked<uint32_t>(Id, period_U32)) || (0 == period_U32))
    {
        period_U32 = Fallback_U32;
    }
    return period_U32;
}

static const char* mbcm_x_nvsKey_aSTR[MBCM_MAX_RELAY_BOARDS_U32] =
{
    "INV_REL_ST_0",     // Invert relay state 0
    "INV_REL_ST_1",     // Invert relay state 1
    "INV_REL_ST_2",     // Invert relay state 2
    "INV_REL_ST_3",     // Invert relay state 3
    "INV_REL_ST_4",     // Invert relay state 4
    "INV_REL_ST_5",     // Invert relay state 5
    "INV_REL_ST_6",     // Invert relay state 6
    "INV_REL_ST_7",     // Invert relay state 7
    "INV_REL_ST_8",     // Invert relay state 8
    "INV_REL_ST_9",     // Invert relay state 9
    "INV_REL_ST_10",    // Invert relay state 10
    "INV_REL_ST_11",    // Invert relay state 11
    "INV_REL_ST_12",    // Invert relay state 12
    "INV_REL_ST_13",    // Invert relay state 13
    "INV_REL_ST_14",    // Invert relay state 14
    "INV_REL_ST_15",    // Invert relay state 15
};

static tB mbcm_updateRelayDesired(tU8* desiredRelayStates_aU8, tB& gpioStatesValid_B)
{
    gpioStatesValid_B = (RTDB_QUALITY_GOOD == rtdp_getQuality(RTDB_DIOM_X_INPUTSTATES));
    tU32 gpioStates_U32 = 0;
    static tU8 prevInvReq_aU8[MBCM_MAX_RELAY_BOARDS_U32] = {};
    tB invertReq_aB[MBCM_MAX_RELAY_BOARDS_U32 * 8] = {};
    if (RTDB_OK != rtdp_readChecked<tU32>(RTDB_DIOM_X_INPUTSTATES, gpioStates_U32) ||
        RTDB_OK != rtdp_readArray<tB>(RTDB_CANM_S_RXRELAYINVERTREQ, invertReq_aB, MBCM_MAX_RELAY_BOARDS_U32 * 8))
    {
        return false;
    }
    for (tU8 i_U8 = 0; i_U8 < MBCM_MAX_RELAY_BOARDS_U32; i_U8++)
    {
        tU8 currInvertReq_U8 = 0;
        for (tU8 j_U8 = 0; j_U8 < 8; j_U8++)
        {
            currInvertReq_U8 |= invertReq_aB[i_U8*8 + j_U8] << j_U8;
        }
        if (currInvertReq_U8 != prevInvReq_aU8[i_U8])
        {
            nvsm_write_tU8S(mbcm_x_nvsKey_aSTR[i_U8], currInvertReq_U8);
            prevInvReq_aU8[i_U8] = currInvertReq_U8;
        }
        if (i_U8 < MBCM_NR_RELAY_BOARDS_FOLLOWING_GPIO_U32)
        {
            desiredRelayStates_aU8[i_U8] = currInvertReq_U8 ^ ((gpioStates_U32 >> (i_U8 * 8)) & 0xFF);
        }
        else
        {
            desiredRelayStates_aU8[i_U8] = currInvertReq_U8;
        }
    }
    // Read back the desired states because RTDB overrides can replace the calculated values.
    if (RTDB_OK != rtdp_writeArray<tU8>(RTDB_MBCM_X_DESIREDRELAYSTATES, desiredRelayStates_aU8, MBCM_MAX_RELAY_BOARDS_U32, 0,
                                             gpioStatesValid_B ? RTDB_QUALITY_GOOD : RTDB_QUALITY_UNRELIABLE))
    {
        return false;
    }
    return RTDB_OK == rtdp_readArray<tU8>(RTDB_MBCM_X_DESIREDRELAYSTATES, desiredRelayStates_aU8, MBCM_MAX_RELAY_BOARDS_U32);
}

void Modbus1_task(void* param_pV)
{
    constexpr tS64 frameGapUs_S64 = 1750;
    tMBCM_RELAYBOARD_STR boards_astr[MBCM_MAX_RELAY_BOARDS_U32];
    tU8 desired_aU8[MBCM_MAX_RELAY_BOARDS_U32] = {};
    tB gpioValid_B = false;
    tB desiredValid_B = false;
    tU8 nextBoard_U8 = 0;
    tU8 activeBoard_U8 = 0;
    tU8 activeFunction_U8 = 0;
    tU8 sentState_U8 = 0;
    tU8 response_aU8[MBCM_RELAY_RESPONSE_BUFFER_SIZE_U32] = {};
    tU32 responseLength_U32 = 0;
    tB waiting_B = false;
    tB discoveryReported_B = false;
    tS64 sentAtUs_S64 = 0;
    tS64 busReadyAtUs_S64 = 0;
    tS64 nextUpdateUs_S64 = 0;
    while (1)
    {
        tS64 nowUs_S64 = esp_timer_get_time();
        if (nowUs_S64 >= nextUpdateUs_S64)
        {
            desiredValid_B = mbcm_updateRelayDesired(desired_aU8, gpioValid_B);
            nextUpdateUs_S64 = esp_timer_get_time() + mbcm_ti_us_readTaskPeriod(
                RTDB_MBCM_TI_US_TASKPERIODRELAY, MBCM_TI_US_FALLBACK_TASK_PERIOD_RELAY_U32);
        }

        tU8 incoming_aU8[32];
        const tS32 length_S32 = uart_read_bytes(MBCM_MB1_UART_NUM_STR, incoming_aU8, sizeof(incoming_aU8), pdMS_TO_TICKS(1));
        nowUs_S64 = esp_timer_get_time();
        if (length_S32 < 0)
        {
            errh_reportError(ERRH_WARNING, MODULE_MBCM, activeBoard_U8, MBCM_API_MB1_RUN_U32, ERRID_MBCM_MB1_RUN_RELAY_UART);
            if (waiting_B)
            {
                boards_astr[activeBoard_U8].failed(nowUs_S64);
                rtdp_setQuality(RTDB_MBCM_X_ACTUALRELAYSTATES, RTDB_QUALITY_UNRELIABLE);
                waiting_B = false;
                busReadyAtUs_S64 = sentAtUs_S64 + static_cast<tS64>(MBCM_RELAY_RESPONSE_BOUND_MS_U32) * 1000 + frameGapUs_S64;
            }
        }
        else if (length_S32 > 0)
        {
            if (!waiting_B && nowUs_S64 >= busReadyAtUs_S64)
            {
                errh_reportError(ERRH_NOTIF, MODULE_MBCM, 0, MBCM_API_MB1_RUN_U32, ERRID_MBCM_MB1_RUN_WRONG_DATA);
            }
            if (busReadyAtUs_S64 < nowUs_S64 + frameGapUs_S64) busReadyAtUs_S64 = nowUs_S64 + frameGapUs_S64;
            if (waiting_B)
            {
                const tMBCM_RELAYRESPONSE_E response_E = mbcm_relayResponseAppend(
                    response_aU8, responseLength_U32, incoming_aU8, static_cast<tU32>(length_S32),
                    activeBoard_U8 + 1, activeFunction_U8);
                if (response_E != MBCM_RELAY_RESPONSE_PENDING)
                {
                    const tB responseValid_B = response_E == MBCM_RELAY_RESPONSE_VALID;
                    if (responseValid_B)
                    {
                        tMBCM_RELAYBOARD_STR& board_str = boards_astr[activeBoard_U8];
                        board_str.state_U8 = (activeFunction_U8 == 0x01) ? response_aU8[3] : sentState_U8;
                        board_str.known_B = true;
                        board_str.succeeded(static_cast<tU32>((nowUs_S64 - sentAtUs_S64 + 999) / 1000));
                        rtdb_quality_t quality_E = RTDB_QUALITY_GOOD;
                        for (const tMBCM_RELAYBOARD_STR& other_str : boards_astr)
                        {
                            if (!other_str.known_B) quality_E = RTDB_QUALITY_UNRELIABLE;
                        }
                        if (RTDB_OK != rtdp_write<tU8>(RTDB_MBCM_X_ACTUALRELAYSTATES, board_str.state_U8, activeBoard_U8, quality_E))
                        {
                            board_str.known_B = false;
                            rtdp_setQuality(RTDB_MBCM_X_ACTUALRELAYSTATES, RTDB_QUALITY_UNRELIABLE);
                        }
                        if (board_str.known_B && desiredValid_B && activeFunction_U8 == 0x01 && board_str.state_U8 != desired_aU8[activeBoard_U8] &&
                            (activeBoard_U8 >= MBCM_NR_RELAY_BOARDS_FOLLOWING_GPIO_U32 || gpioValid_B))
                        {
                            nextBoard_U8 = activeBoard_U8;
                        }
                    }
                    else
                    {
                        boards_astr[activeBoard_U8].failed(nowUs_S64);
                        rtdp_setQuality(RTDB_MBCM_X_ACTUALRELAYSTATES, RTDB_QUALITY_UNRELIABLE);
                        errh_reportError(ERRH_NOTIF, MODULE_MBCM, activeBoard_U8, MBCM_API_MB1_RUN_U32, ERRID_MBCM_MB1_RUN_WRONG_DATA_2);
                        const tS64 quarantine_S64 = sentAtUs_S64 + static_cast<tS64>(MBCM_RELAY_RESPONSE_BOUND_MS_U32) * 1000 + frameGapUs_S64;
                        if (busReadyAtUs_S64 < quarantine_S64) busReadyAtUs_S64 = quarantine_S64;
                    }
                    waiting_B = false;
                }
            }
        }

        if (waiting_B && nowUs_S64 - sentAtUs_S64 >= static_cast<tS64>(boards_astr[activeBoard_U8].timeoutMs_U32) * 1000)
        {
            boards_astr[activeBoard_U8].failed(nowUs_S64);
            rtdp_setQuality(RTDB_MBCM_X_ACTUALRELAYSTATES, RTDB_QUALITY_UNRELIABLE);
            const tU32 expected_U32 = (activeFunction_U8 == 0x01) ? 6 : 8;
            errh_reportError(ERRH_NOTIF, MODULE_MBCM, activeBoard_U8, MBCM_API_MB1_RUN_U32,
                             responseLength_U32 >= expected_U32 ? ERRID_MBCM_MB1_RUN_WRONG_DATA_3 : ERRID_MBCM_MB1_RUN_RELAY_TIMEOUT);
            waiting_B = false;
            // A late acknowledgement does not identify the written value; wait out the response bound.
            const tS64 quarantine_S64 = sentAtUs_S64 + static_cast<tS64>(MBCM_RELAY_RESPONSE_BOUND_MS_U32) * 1000 + frameGapUs_S64;
            if (busReadyAtUs_S64 < quarantine_S64) busReadyAtUs_S64 = quarantine_S64;
        }

        if (!waiting_B && !discoveryReported_B && nowUs_S64 >= MBCM_RELAY_DISCOVERY_END_US_S64)
        {
            for (tU8 index_U8 = 0; index_U8 < MBCM_MAX_RELAY_BOARDS_U32; index_U8++)
            {
                if (!boards_astr[index_U8].seen_B)
                {
                    errh_reportError(ERRH_NOTIF, MODULE_MBCM, index_U8, MBCM_API_MB1_RUN_U32, ERRID_MBCM_MB1_RUN_RELAY_NOT_DISCOVERED);
                }
            }
            discoveryReported_B = true;
        }

        if (length_S32 >= 0 && !waiting_B && nowUs_S64 >= busReadyAtUs_S64)
        {
            for (tU8 offset_U8 = 0; offset_U8 < MBCM_MAX_RELAY_BOARDS_U32; offset_U8++)
            {
                const tU8 index_U8 = (nextBoard_U8 + offset_U8) % MBCM_MAX_RELAY_BOARDS_U32;
                tMBCM_RELAYBOARD_STR& board_str = boards_astr[index_U8];
                if (!board_str.shouldPoll(nowUs_S64)) continue;
                if (board_str.known_B && !desiredValid_B) continue;
                if (board_str.known_B && (index_U8 < MBCM_NR_RELAY_BOARDS_FOLLOWING_GPIO_U32) && !gpioValid_B) continue;
                if (board_str.known_B && board_str.state_U8 == desired_aU8[index_U8]) continue;

                activeBoard_U8 = index_U8;
                activeFunction_U8 = board_str.known_B ? 0x0F : 0x01;
                sentState_U8 = desired_aU8[index_U8];
                tU8 request_aU8[10] = {static_cast<tU8>(index_U8 + 1), activeFunction_U8, 0, 0, 0, 8, 1, sentState_U8, 0, 0};
                const tU32 payloadLength_U32 = (activeFunction_U8 == 0x01) ? 6 : 8;
                const tU16 crc_U16 = crcm_CRC16_Modbus(request_aU8, payloadLength_U32);
                request_aU8[payloadLength_U32] = crc_U16 >> 8;
                request_aU8[payloadLength_U32 + 1] = crc_U16 & 0xFF;
                const tS32 written_S32 = uart_write_bytes(MBCM_MB1_UART_NUM_STR, reinterpret_cast<const char*>(request_aU8), payloadLength_U32 + 2);
                const tS32 txResult_S32 = uart_wait_tx_done(MBCM_MB1_UART_NUM_STR, pdMS_TO_TICKS(10));
                sentAtUs_S64 = esp_timer_get_time();
                responseLength_U32 = 0;
                nextBoard_U8 = (index_U8 + 1) % MBCM_MAX_RELAY_BOARDS_U32;
                if (written_S32 != static_cast<tS32>(payloadLength_U32 + 2) || txResult_S32 != ESP_OK)
                {
                    board_str.failed(sentAtUs_S64);
                    rtdp_setQuality(RTDB_MBCM_X_ACTUALRELAYSTATES, RTDB_QUALITY_UNRELIABLE);
                    errh_reportError(ERRH_WARNING, MODULE_MBCM, index_U8, MBCM_API_MB1_RUN_U32, ERRID_MBCM_MB1_RUN_RELAY_UART_2);
                    busReadyAtUs_S64 = sentAtUs_S64 + static_cast<tS64>(MBCM_RELAY_RESPONSE_BOUND_MS_U32) * 1000 + frameGapUs_S64;
                }
                else
                {
                    waiting_B = true;
                }
                break;
            }
        }
    }
}

static void mbcm_meterFailed(tMBCM_METER_STR& meter_str, tU8 index_U8, tS64 nowUs_S64, tU32 error_U32)
{
    meter_str.failed(nowUs_S64);
    rtdp_setQuality(static_cast<rtdb_id_t>(RTDB_MBCM_X_SDM120MREADINGS_0 + index_U8), RTDB_QUALITY_BAD);
    errh_reportError(ERRH_NOTIF, MODULE_MBCM, index_U8, MBCM_API_MB2_RUN_U32,
                     error_U32 == MBCM_ERR_METER_TIMEOUT_U32 ? ERRID_MBCM_MB2_RUN_METER_FAILURE_TIMEOUT
                                                            : ERRID_MBCM_MB2_RUN_METER_FAILURE_WRONG_DATA);
}

static void mbcm_meterQuarantine(tS64 sentAtUs_S64, tS64& busReadyAtUs_S64)
{
    constexpr tS64 frameGapUs_S64 = 3646;
    const tS64 quarantine_S64 = sentAtUs_S64 + static_cast<tS64>(MBCM_METER_RESPONSE_BOUND_MS_U32) * 1000 + frameGapUs_S64;
    if (busReadyAtUs_S64 < quarantine_S64) busReadyAtUs_S64 = quarantine_S64;
}

static void mbcm_queueMeterPairs(tMBCM_METER_STR* meters_pstr)
{
    static tB queueFull_B = false;
    for (tU8 meter_U8 = 0; meter_U8 < MBCM_MAX_PWR_METERS_U32; meter_U8++)
    {
        if (!meters_pstr[meter_U8].queueCanPairs(meter_U8, canm_queueMeterPair))
        {
            if (!queueFull_B)
            {
                errh_reportError(ERRH_WARNING, MODULE_CANM, meter_U8, CANM_API_METER_TX_U32, ERRID_CANM_METER_TX_METER_QUEUE_FULL);
                queueFull_B = true;
            }
            return;
        }
    }
    queueFull_B = false;
}

void Modbus2_task(void* param_pV)
{
    constexpr tS64 frameGapUs_S64 = 3646;
    tMBCM_METER_STR meters_astr[MBCM_MAX_PWR_METERS_U32];
    tU8 discoveryNext_U8 = 0;
    tU8 nextMeter_U8 = 0;
    tU8 activeMeter_U8 = 0;
    tB activeDiscovery_B = false;
    tB waiting_B = false;
    tU8 response_aU8[MBCM_MODBUS_RESPONSE_BUFFER_SIZE_U32] = {};
    tU32 responseLength_U32 = 0;
    tS64 sentAtUs_S64 = 0;
    tS64 busReadyAtUs_S64 = 0;
    tS64 nextSendUs_S64 = 0;

    while (1)
    {
        tU8 incoming_aU8[32];
        const tS32 length_S32 = uart_read_bytes(MBCM_MB2_UART_NUM_STR, incoming_aU8, sizeof(incoming_aU8), pdMS_TO_TICKS(1));
        const tS64 nowUs_S64 = esp_timer_get_time();
        if (length_S32 < 0)
        {
            errh_reportError(ERRH_WARNING, MODULE_MBCM, activeMeter_U8, MBCM_API_MB2_RUN_U32, ERRID_MBCM_MB2_RUN_METER_UART);
            if (waiting_B)
            {
                meters_astr[activeMeter_U8].failed(nowUs_S64);
                rtdp_setQuality(static_cast<rtdb_id_t>(RTDB_MBCM_X_SDM120MREADINGS_0 + activeMeter_U8), RTDB_QUALITY_BAD);
                if (activeDiscovery_B) discoveryNext_U8 = activeMeter_U8;
                waiting_B = false;
                mbcm_meterQuarantine(sentAtUs_S64, busReadyAtUs_S64);
            }
        }
        else if (length_S32 > 0)
        {
            if (!waiting_B && nowUs_S64 >= busReadyAtUs_S64)
            {
                errh_reportError(ERRH_NOTIF, MODULE_MBCM, 0, MBCM_API_MB2_RUN_U32, ERRID_MBCM_MB2_RUN_WRONG_DATA);
            }
            if (busReadyAtUs_S64 < nowUs_S64 + frameGapUs_S64) busReadyAtUs_S64 = nowUs_S64 + frameGapUs_S64;
            if (waiting_B)
            {
                const tMBCM_RESPONSE_E response_E = mbcm_responseAppend(
                    response_aU8, responseLength_U32, incoming_aU8, static_cast<tU32>(length_S32),
                    activeMeter_U8 + 1, 0x04, MBCM_METER_RESPONSE_LENGTH_U32, mbcm_meterResponseValid);
                if (response_E != MBCM_RESPONSE_PENDING)
                {
                    tMBCM_METER_STR& meter_str = meters_astr[activeMeter_U8];
                    meter_str.seen_B = true;
                    const tF32 value_F32 = (response_E == MBCM_RESPONSE_VALID) ? mbcm_meterResponseValue(response_aU8) : 0.0f;
                    if (response_E == MBCM_RESPONSE_VALID && std::isfinite(value_F32))
                    {
                        meter_str.succeeded(static_cast<tU32>((nowUs_S64 - sentAtUs_S64 + 999) / 1000));
                        const tU32 readingsMask_U32 = meter_str.readingsMask_U32 | (1U << meter_str.nextReading_U8);
                        const rtdb_quality_t quality_E = readingsMask_U32 == MBCM_METER_ALL_READINGS_U32 ?
                                                         RTDB_QUALITY_GOOD : RTDB_QUALITY_UNRELIABLE;
                        if (RTDB_OK == rtdp_write<tF32>(static_cast<rtdb_id_t>(RTDB_MBCM_X_SDM120MREADINGS_0 + activeMeter_U8),
                                                         value_F32, meter_str.nextReading_U8, quality_E))
                        {
                            tF32 published_F32 = 0.0f;
                            if (RTDB_OK == rtdp_readChecked<tF32>(static_cast<rtdb_id_t>(RTDB_MBCM_X_SDM120MREADINGS_0 + activeMeter_U8),
                                                                   published_F32, meter_str.nextReading_U8) && std::isfinite(published_F32))
                            {
                                meter_str.readingsMask_U32 = readingsMask_U32;
                                meter_str.updateCanReading(meter_str.nextReading_U8, published_F32);
                            }
                            else
                            {
                                meter_str.readingsMask_U32 = 0;
                                meter_str.canFreshMask_U32 = 0;
                                rtdp_setQuality(static_cast<rtdb_id_t>(RTDB_MBCM_X_SDM120MREADINGS_0 + activeMeter_U8), RTDB_QUALITY_BAD);
                                errh_reportError(ERRH_WARNING, MODULE_MBCM, activeMeter_U8, MBCM_API_MB2_RUN_U32, ERRID_MBCM_MB2_RUN_WRONG_DATA_2);
                            }
                        }
                        else
                        {
                            meter_str.readingsMask_U32 = 0;
                            meter_str.canFreshMask_U32 = 0;
                            rtdp_setQuality(static_cast<rtdb_id_t>(RTDB_MBCM_X_SDM120MREADINGS_0 + activeMeter_U8), RTDB_QUALITY_BAD);
                        }
                    }
                    else
                    {
                        mbcm_meterFailed(meter_str, activeMeter_U8, nowUs_S64, MBCM_ERR_WRONG_DATA_U32);
                        mbcm_meterQuarantine(sentAtUs_S64, busReadyAtUs_S64);
                    }
                    meter_str.advanceReading();
                    waiting_B = false;
                }
            }
        }

        if (waiting_B && nowUs_S64 - sentAtUs_S64 >= static_cast<tS64>(meters_astr[activeMeter_U8].timeoutMs_U32) * 1000)
        {
            tMBCM_METER_STR& meter_str = meters_astr[activeMeter_U8];
            mbcm_meterFailed(meter_str, activeMeter_U8, nowUs_S64,
                             responseLength_U32 >= MBCM_METER_RESPONSE_LENGTH_U32 ? MBCM_ERR_WRONG_DATA_U32 : MBCM_ERR_METER_TIMEOUT_U32);
            if (activeDiscovery_B && !meter_str.seen_B)
            {
                errh_reportError(ERRH_NOTIF, MODULE_MBCM, activeMeter_U8, MBCM_API_MB2_RUN_U32, ERRID_MBCM_MB2_RUN_METER_NOT_DISCOVERED);
            }
            waiting_B = false;
            mbcm_meterQuarantine(sentAtUs_S64, busReadyAtUs_S64);
        }

        mbcm_queueMeterPairs(meters_astr);

        if (length_S32 >= 0 && !waiting_B && nowUs_S64 >= busReadyAtUs_S64 && nowUs_S64 >= nextSendUs_S64)
        {
            activeDiscovery_B = discoveryNext_U8 < MBCM_MAX_PWR_METERS_U32;
            if (mbcm_meterSelect(meters_astr, MBCM_MAX_PWR_METERS_U32, discoveryNext_U8,
                                 nextMeter_U8, nowUs_S64, activeMeter_U8))
            {
                tMBCM_METER_STR& meter_str = meters_astr[activeMeter_U8];
                const tU16 register_U16 = mbcm_sdm120mStartAddrs_aU16[meter_str.nextReading_U8];
                tU8 request_aU8[8] = {static_cast<tU8>(activeMeter_U8 + 1), 0x04,
                                      static_cast<tU8>(register_U16 >> 8), static_cast<tU8>(register_U16),
                                      0, 2, 0, 0};
                const tU16 crc_U16 = crcm_CRC16_Modbus(request_aU8, 6);
                request_aU8[6] = crc_U16 >> 8;
                request_aU8[7] = crc_U16 & 0xFF;
                const tU32 periodUs_U32 = mbcm_ti_us_readTaskPeriod(RTDB_MBCM_TI_US_TASKPERIODPWRMETER,
                                                                     MBCM_TI_US_FALLBACK_TASK_PERIOD_PWRMETER_U32);
                const tS64 startedAtUs_S64 = esp_timer_get_time();
                const tS32 written_S32 = uart_write_bytes(MBCM_MB2_UART_NUM_STR, reinterpret_cast<const char*>(request_aU8), sizeof(request_aU8));
                const tS32 txResult_S32 = uart_wait_tx_done(MBCM_MB2_UART_NUM_STR, pdMS_TO_TICKS(20));
                sentAtUs_S64 = esp_timer_get_time();
                nextSendUs_S64 = startedAtUs_S64 + periodUs_U32;
                responseLength_U32 = 0;
                if (written_S32 != static_cast<tS32>(sizeof(request_aU8)) || txResult_S32 != ESP_OK)
                {
                    mbcm_meterFailed(meter_str, activeMeter_U8, sentAtUs_S64, MBCM_ERR_METER_UART_U32);
                    mbcm_meterQuarantine(sentAtUs_S64, busReadyAtUs_S64);
                }
                else
                {
                    if (activeDiscovery_B) discoveryNext_U8++;
                    nextMeter_U8 = (activeMeter_U8 + 1) % MBCM_MAX_PWR_METERS_U32;
                    waiting_B = true;
                }
            }
        }
    }
}

void Modbus_prerunTask(void* param)
{
    {
        // Start the command tasks
        xTaskCreatePinnedToCore(
        Modbus1_task,    // Function that should be called
        "Modbus1_task",   // Name of the task (for debugging)
        8192,            // Stack size (bytes)
        NULL,            // Parameter to pass
        1,               // Task priority
        NULL,            // Task handle
        1                // run on core 1
        );

        xTaskCreatePinnedToCore(
        Modbus2_task,    // Function that should be called
        "Modbus2_task",   // Name of the task (for debugging)
        8192,            // Stack size (bytes)
        NULL,            // Parameter to pass
        1,               // Task priority
        NULL,            // Task handle
        1                // run on core 1
        );
    }
    vTaskDelete( NULL ); // task completed
}

static void mbcm_updateDesiredRelayState(void)
{
    tB invertReq_aB[MBCM_MAX_RELAY_BOARDS_U32 * 8] = {};
    for (tU8 i = 0; i < MBCM_MAX_RELAY_BOARDS_U32; i++)
    {
        tU8 invertRelayState_U8 = 0;
        tU32 error_U32 = nvsm_read_tU8S(mbcm_x_nvsKey_aSTR[i], &invertRelayState_U8);
        if (ESP_ERR_NVS_NOT_FOUND == error_U32)
        {
            nvsm_write_tU8S(mbcm_x_nvsKey_aSTR[i], 0);
        }
        else if (ESP_OK != error_U32)
        {
            errh_reportError(ERRH_WARNING, MODULE_MBCM, error_U32, MBCM_API_INIT_U32, ERRID_MBCM_INIT_CANNOT_READ_U8);
        }

        for (tU8 j = 0; j < 8; j++)
        {
            invertReq_aB[i*8 + j] = (invertRelayState_U8 >> j) & 0x01;
        }
    }
    rtdp_writeArray<tB>(RTDB_CANM_S_RXRELAYINVERTREQ, invertReq_aB, MBCM_MAX_RELAY_BOARDS_U32 * 8);
}

void mbcm_init(tMBCM_INITDATA_STR* mbcmCfg)
{
    if (true == mbcm_s_moduleInit_tB)
    {
        errh_reportError(ERRH_NOTIF, MODULE_MBCM, 0, MBCM_API_INIT_U32, ERRID_MBCM_INIT_ERRH_MODULE_ALREADY_INIT);
    }
    else if (NULL == mbcmCfg)
    {
        errh_reportError(ERRH_ERROR_CRITICAL, MODULE_MBCM, 0, MBCM_API_INIT_U32, ERRID_MBCM_INIT_ERRH_POINTER_IS_NULL);
    }
    else
    {
        mbcm_s_moduleInit_tB = true;    // only init once

        mbcm_updateDesiredRelayState();

        // Set Modbus 1 UART parameters
        uart_config_t uart1_config = {
            .baud_rate = MBCM_MB1_BAUDRATE_U32,
            .data_bits = UART_DATA_8_BITS,
            .parity = UART_PARITY_DISABLE,
            .stop_bits = UART_STOP_BITS_1,
            .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
            .rx_flow_ctrl_thresh = 122,
            .source_clk = UART_SCLK_APB,
            .flags = {
                .backup_before_sleep = 0,
            }
        };
        uart_driver_install(MBCM_MB1_UART_NUM_STR, 1024, 0, 0, NULL, 0);
        uart_param_config(MBCM_MB1_UART_NUM_STR, &uart1_config);
        uart_set_pin(MBCM_MB1_UART_NUM_STR, PINA_MB_1_TX, PINA_MB_1_RX, PINA_MB_1_DE, UART_PIN_NO_CHANGE);
        uart_set_mode(MBCM_MB1_UART_NUM_STR, UART_MODE_RS485_HALF_DUPLEX);

        // Set Modbus 2 UART parameters
        uart_config_t uart2_config = {
            .baud_rate = MBCM_MB2_BAUDRATE_U32,
            .data_bits = UART_DATA_8_BITS,
            .parity = UART_PARITY_DISABLE,
            .stop_bits = UART_STOP_BITS_1,
            .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
            .rx_flow_ctrl_thresh = 122,
            .source_clk = UART_SCLK_APB,
            .flags = {
                .backup_before_sleep = 0,
            }
        };
        uart_driver_install(MBCM_MB2_UART_NUM_STR, 1024, 0, 0, NULL, 0);
        uart_param_config(MBCM_MB2_UART_NUM_STR, &uart2_config);
        uart_set_pin(MBCM_MB2_UART_NUM_STR, PINA_MB_2_TX, PINA_MB_2_RX, PINA_MB_2_DE, UART_PIN_NO_CHANGE);
        uart_set_mode(MBCM_MB2_UART_NUM_STR, UART_MODE_RS485_HALF_DUPLEX);

        uart_flush_input(MBCM_MB1_UART_NUM_STR);
        uart_flush_input(MBCM_MB2_UART_NUM_STR);

        xTaskCreatePinnedToCore(
        Modbus_prerunTask,    // Function that should be called
        "Modbus_prerunTask",   // Name of the task (for debugging)
        8192,            // Stack size (bytes)
        NULL,            // Parameter to pass
        1,               // Task priority
        NULL,            // Task handle
        1                // run on core 1
        );
    }
}