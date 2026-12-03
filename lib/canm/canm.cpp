#include "canm.h"
#include "rtdp.h"
#include "mdll.h"
#include <atomic>
#include <cstring>

using namespace rtdb;

#define CANM_ti_ms_TASK_DELAY_FALLBACK_U32 ((tU32) 5)
constexpr tU32 CANM_METER_QUEUE_CAPACITY_U32 = 32;
constexpr tU32 CANM_METER_PAIRS_U32 = (RTDB_MBCM_X_SDM120MREADINGS_0_SIZE + 1) / 2;

static_assert(CANM_MAX_PWR_METERS_U32 == RTDB_MBCM_SDM120M_METER_COUNT, "Power meters of CANM and the RTDB schema must match");
static_assert(CANM_MAX_RELAY_BOARDS_U32 * 8 == RTDB_CANM_S_TXRELAYSTATES_SIZE, "Relay states of CANM and the RTDB schema must match");

static tB canm_s_moduleInit_tB = false;

tCANM_INITDATA_STR canm_x_config_str = {
    .ti_ms_taskDelay_U32 = CANM_ti_ms_TASK_DELAY_FALLBACK_U32,
    .canm_send_callback = nullptr,
    .canm_receive_callback = nullptr,
};

tCANM_X_CANMSGDATA_STR canm_x_canMsgs_astr[NUM_OF_CAN_MSG];

// Single producer: Modbus2_task; single consumer: canm_transceive_run_5ms.
static tCANM_MSG canm_meterQueue_astr[CANM_METER_QUEUE_CAPACITY_U32];
static std::atomic<tU32> canm_meterHead_U32{0};
static std::atomic<tU32> canm_meterTail_U32{0};

tB canm_queueMeterPair(tU8 Meter_U8, tU8 Pair_U8, tF32 First_F32, tF32 Second_F32)
{
    if (Meter_U8 >= CANM_MAX_PWR_METERS_U32 || Pair_U8 >= CANM_METER_PAIRS_U32)
    {
        errh_reportError(ERRH_WARNING, MODULE_CANM, Meter_U8, CANM_API_METER_TX_U32, ERRID_CANM_METER_TX_METER_INDEX);
        return false;
    }
    const tU32 head_U32 = canm_meterHead_U32.load(std::memory_order_relaxed);
    if (head_U32 - canm_meterTail_U32.load(std::memory_order_acquire) >= CANM_METER_QUEUE_CAPACITY_U32)
    {
        return false;
    }

    tCANM_MSG& msg_str = canm_meterQueue_astr[head_U32 % CANM_METER_QUEUE_CAPACITY_U32];
    msg_str = {};
    msg_str.identifier = 0x1F5 + Meter_U8 * CANM_METER_PAIRS_U32 + Pair_U8;
    msg_str.data_length_code = 8;
    tU32 values_aU32[2];
    static_assert(sizeof(tF32) == sizeof(tU32), "Meter values require 32-bit floats");
    std::memcpy(&values_aU32[0], &First_F32, sizeof(tU32));
    std::memcpy(&values_aU32[1], &Second_F32, sizeof(tU32));
    for (tU8 value_U8 = 0; value_U8 < 2; value_U8++)
    {
        for (tU8 byte_U8 = 0; byte_U8 < 4; byte_U8++)
        {
            msg_str.data[value_U8 * 4 + byte_U8] = (values_aU32[value_U8] >> (byte_U8 * 8)) & 0xFF;
        }
    }
    canm_meterHead_U32.store(head_U32 + 1, std::memory_order_release);
    return true;
}

void canm_init(tCANM_INITDATA_STR* CanmCfg)
{
    if (true == canm_s_moduleInit_tB)
    {
        errh_reportError(ERRH_NOTIF, MODULE_CANM, 0, CANM_API_INIT_U32, ERRID_CANM_INIT_ERRH_MODULE_ALREADY_INIT);
    }
    else if (NULL == CanmCfg)
    {
        errh_reportError(ERRH_ERROR_CRITICAL, MODULE_CANM, 0, CANM_API_INIT_U32, ERRID_CANM_INIT_ERRH_POINTER_IS_NULL);
    }
    else
    {
        for (uint16_t canMsgIndx_U16 = 0; canMsgIndx_U16 < NUM_OF_CAN_MSG; canMsgIndx_U16++)
        {
            canm_x_canMsgs_astr[canMsgIndx_U16].canRdyForTx_tB = 0;                // set transmit flag to 0 on init
            canm_x_canMsgs_astr[canMsgIndx_U16].canMsg_str.data_length_code = 8;    // all messages are DLC 8
            canm_x_canMsgs_astr[canMsgIndx_U16].canMsg_str.data[0] = 0;             // clear the data location
            canm_x_canMsgs_astr[canMsgIndx_U16].canMsg_str.data[1] = 0;
            canm_x_canMsgs_astr[canMsgIndx_U16].canMsg_str.data[2] = 0;
            canm_x_canMsgs_astr[canMsgIndx_U16].canMsg_str.data[3] = 0;
            canm_x_canMsgs_astr[canMsgIndx_U16].canMsg_str.data[4] = 0;
            canm_x_canMsgs_astr[canMsgIndx_U16].canMsg_str.data[5] = 0;
            canm_x_canMsgs_astr[canMsgIndx_U16].canMsg_str.data[6] = 0;
            canm_x_canMsgs_astr[canMsgIndx_U16].canMsg_str.data[7] = 0;
        }

        canm_x_config_str.ti_ms_taskDelay_U32 = CanmCfg->ti_ms_taskDelay_U32;
        canm_x_config_str.canm_send_callback = CanmCfg->canm_send_callback;
        canm_x_config_str.canm_receive_callback = CanmCfg->canm_receive_callback;

        canm_s_moduleInit_tB = true;    // only init once
    }
}

static void canm_saveMsg(tCANM_CANMSGINDX_E MsgIndx_E, tCANM_MSG* SourceMsg_pstr)
{
    // get CAN message pointer to where the data should be saved
    tCANM_X_CANMSGDATA_STR* destMsg_pstr = canm_pstr_readCanMsgData(MsgIndx_E);

    // copy the data from source message to destination message
    for (uint8_t i = 0; i < SourceMsg_pstr->data_length_code; i++)
    {
        destMsg_pstr->canMsg_str.data[i] = SourceMsg_pstr->data[i];
    }

    // save message ID
    destMsg_pstr->canMsg_str.identifier = SourceMsg_pstr->identifier;

    // flag that message is ready to be parsed
    destMsg_pstr->canRdyForParse_tB = 1;
}

void canm_transceive_run_5ms(void)
{
    tERRH_CANEVENT_STR error_str;
    if (errh_canPeek(error_str))
    {
        tCANM_MSG message_str = {};
        message_str.identifier = ERRH_CAN_ID_U32;
        message_str.data_length_code = 8;
        message_str.data[0] = error_str.moduleId_U8;
        message_str.data[1] = error_str.severity_U8;
        message_str.data[2] = error_str.errorId_U16 & 0xFF;
        message_str.data[3] = error_str.errorId_U16 >> 8;
        for (tU8 i_U8 = 0; i_U8 < 4; i_U8++)
        {
            message_str.data[4 + i_U8] = (error_str.instanceId_U32 >> (8 * i_U8)) & 0xFF;
        }
        if (NO_ERROR == canm_x_config_str.canm_send_callback(&message_str))
        {
            errh_canPop(error_str);
        }
    }

    // transmit
    {
        // TODO: update
        // check if any messages are waiting to be sent
        for (uint16_t msgIndx_U16 = 0; msgIndx_U16 < NUM_OF_CAN_MSG; msgIndx_U16++)
        {
            // get message data pointer
            tCANM_X_CANMSGDATA_STR* canMsgPtr = canm_pstr_readCanMsgData((tCANM_CANMSGINDX_E) msgIndx_U16);

            // check if message needs to be sent
            if (1 == canMsgPtr->canRdyForTx_tB)
            {
                // try to copy the message into hardware transmit buffer
                if (NO_ERROR == canm_x_config_str.canm_send_callback(&canMsgPtr->canMsg_str))
                {
                    // clear "send" flag if copy was successful
                    canMsgPtr->canRdyForTx_tB = false;
                    break;
                }
            }
        }
    }
    // (new) transmit
    {
        static uint32_t cntr_100ms = 0;  // counter for 100ms transmit
        {
            cntr_100ms += canm_x_config_str.ti_ms_taskDelay_U32;

            if (100 <= cntr_100ms)
            {
                // send 0x150 GPIO feedback status
                {
                    static tCANM_MSG canMsg_0x150 = {};
                    canMsg_0x150.identifier = 0x150;
                    canMsg_0x150.data_length_code = 8;
                    // publish the states to RTDB and send what is read back from there, so that an override reaches the bus
                    tU32 gpioStates = rtdp_read<uint32_t>(RTDB_DIOM_X_INPUTSTATES);
                    tB txGpioStates_aB[RTDB_CANM_S_TXGPIOSTATES_SIZE] = {};
                    for (tU8 gpioIndx_U8 = 0; gpioIndx_U8 < RTDB_CANM_S_TXGPIOSTATES_SIZE; gpioIndx_U8++)
                    {
                        txGpioStates_aB[gpioIndx_U8] = (gpioStates >> gpioIndx_U8) & 0x01;
                    }
                    rtdp_writeArray<tB>(RTDB_CANM_S_TXGPIOSTATES, txGpioStates_aB, RTDB_CANM_S_TXGPIOSTATES_SIZE, 0, rtdp_getQuality(RTDB_DIOM_X_INPUTSTATES));
                    rtdp_readArray<tB>(RTDB_CANM_S_TXGPIOSTATES, txGpioStates_aB, RTDB_CANM_S_TXGPIOSTATES_SIZE);
                    for (tU8 byteIndx_U8 = 0; byteIndx_U8 < 4; byteIndx_U8++)
                    {
                        canMsg_0x150.data[byteIndx_U8] = 0;    // clear the data location
                        for (tU8 bitIndx_U8 = 0; bitIndx_U8 < 8; bitIndx_U8++)
                        {
                            canMsg_0x150.data[byteIndx_U8] |= (txGpioStates_aB[(byteIndx_U8 * 8) + bitIndx_U8] << bitIndx_U8);
                        }
                    }
                    canm_x_config_str.canm_send_callback(&canMsg_0x150);
                }
                // send 0x110 and 0x111 Relay feedback status
                {
                    tU8 actualRelayStates_aU8[RTDB_MBCM_X_ACTUALRELAYSTATES_SIZE] = {};
                    tB txRelayStates_aB[RTDB_CANM_S_TXRELAYSTATES_SIZE] = {};
                    rtdp_readArray<uint8_t>(RTDB_MBCM_X_ACTUALRELAYSTATES, actualRelayStates_aU8, RTDB_MBCM_X_ACTUALRELAYSTATES_SIZE);
                    for (tU8 relayIndx_U8 = 0; relayIndx_U8 < RTDB_CANM_S_TXRELAYSTATES_SIZE; relayIndx_U8++)
                    {
                        txRelayStates_aB[relayIndx_U8] = (actualRelayStates_aU8[relayIndx_U8 / 8] >> (relayIndx_U8 % 8)) & 0x01;
                    }
                    rtdp_writeArray<tB>(RTDB_CANM_S_TXRELAYSTATES, txRelayStates_aB, RTDB_CANM_S_TXRELAYSTATES_SIZE, 0, rtdp_getQuality(RTDB_MBCM_X_ACTUALRELAYSTATES));
                    rtdp_readArray<tB>(RTDB_CANM_S_TXRELAYSTATES, txRelayStates_aB, RTDB_CANM_S_TXRELAYSTATES_SIZE);

                    static tCANM_MSG canMsg_0x110 = {};
                    static tCANM_MSG canMsg_0x111 = {};
                    canMsg_0x110.identifier = 0x110;
                    canMsg_0x110.data_length_code = 8;
                    canMsg_0x111.identifier = 0x111;
                    canMsg_0x111.data_length_code = 8;
                    for (tU8 byteIndx_U8 = 0; byteIndx_U8 < 8; byteIndx_U8++)
                    {
                        canMsg_0x110.data[byteIndx_U8] = 0;    // clear the data location
                        canMsg_0x111.data[byteIndx_U8] = 0;
                        for (tU8 bitIndx_U8 = 0; bitIndx_U8 < 8; bitIndx_U8++)
                        {
                            canMsg_0x110.data[byteIndx_U8] |= (txRelayStates_aB[(byteIndx_U8 * 8) + bitIndx_U8] << bitIndx_U8);
                            canMsg_0x111.data[byteIndx_U8] |= (txRelayStates_aB[64 + (byteIndx_U8 * 8) + bitIndx_U8] << bitIndx_U8);
                        }
                    }
                    canm_x_config_str.canm_send_callback(&canMsg_0x110);
                    canm_x_config_str.canm_send_callback(&canMsg_0x111);
                }
                cntr_100ms = 0;
            }
            // A failed send remains at the head of the queue for the next run.
            {
                static tB sendFailed_B = false;
                const tU32 tail_U32 = canm_meterTail_U32.load(std::memory_order_relaxed);
                if (tail_U32 != canm_meterHead_U32.load(std::memory_order_acquire))
                {
                    const tCANM_MSG& msg_str = canm_meterQueue_astr[tail_U32 % CANM_METER_QUEUE_CAPACITY_U32];
                    if (NO_ERROR == canm_x_config_str.canm_send_callback(&msg_str))
                    {
                        canm_meterTail_U32.store(tail_U32 + 1, std::memory_order_release);
                        sendFailed_B = false;
                    }
                    else if (!sendFailed_B)
                    {
                        errh_reportError(ERRH_WARNING, MODULE_CANM, msg_str.identifier, CANM_API_METER_TX_U32, ERRID_CANM_METER_TX_METER_SEND);
                        sendFailed_B = true;
                    }
                }
            }

            // event based
            {
                tB dimmerRdyFlags_aB[10] = {};
                rtdp_readArray<tB>(RTDB_DIMH_S_TXDIMMERRDYFLAG, dimmerRdyFlags_aB, 10);   // TODO: update 10 dimmer outputs
                for (tU8 i = 0; i < 10; i++)
                {
                    if (dimmerRdyFlags_aB[i])
                    {
                        rtdp_write<tB>(RTDB_DIMH_S_TXDIMMERRDYFLAG, false, i);
                        tU32 dimmTime_U32 = rtdp_read<uint32_t>(RTDB_DIMH_TI_MS_TXDIMMERTIME, i);
                        tU16 dimmVal_U16 = rtdp_read<uint16_t>(RTDB_DIMH_X_TXDIMMERVAL, i);
                        tU32 dimmMask_U32 = 0x01 << i;
                        tCANM_MSG canMsg_dimmer = {};
                        canMsg_dimmer.identifier = 0x95;
                        canMsg_dimmer.data_length_code = 8;


                        canMsg_dimmer.data[0] = (dimmTime_U32 >>  0) & 0xFF;
                        canMsg_dimmer.data[1] = (dimmTime_U32 >>  8) & 0xFF;
                        canMsg_dimmer.data[2] = (dimmTime_U32 >> 16) & 0xFF;
                        canMsg_dimmer.data[3] = (dimmVal_U16 >> 0) & 0xFF;
                        canMsg_dimmer.data[4] = (dimmVal_U16 >> 8) & 0x03;
                        canMsg_dimmer.data[5] = (dimmMask_U32 >>  0) & 0xFF;
                        canMsg_dimmer.data[6] = (dimmMask_U32 >>  8) & 0xFF;
                        canMsg_dimmer.data[7] = (dimmMask_U32 >> 16) & 0xFF;

                        canm_x_config_str.canm_send_callback(&canMsg_dimmer);
                    }
                }
            }
        }
    }

    // receive
    {
        tCANM_MSG rxMessage;
        if (NO_ERROR == canm_x_config_str.canm_receive_callback(&rxMessage))
        {
            uint32_t rxId = rxMessage.identifier;
            switch (rxId)
            {
                // message CAN_RELAY_INVERT_REQUEST_MESSAGE
                case (0x100):
                case (0x101):
                {
                    tB relayInvertReq_aB[64] = {};
                    for (tU8 i = 0; i < 64; i++)
                    {
                        relayInvertReq_aB[i] = (rxMessage.data[i / 8] >> (i % 8)) & 0x01;
                    }
                    rtdp_writeArray<tB>(RTDB_CANM_S_RXRELAYINVERTREQ, relayInvertReq_aB, 64, (0x100 == rxId) ? 0 : 64);
                    break;
                }
                // message CAN_DIMMER_EXT_COMMAND_MESSAGE
                case (0x95):
                {
                    tU32 indexes_U32 = (rxMessage.data[5] << 0) |
                                       (rxMessage.data[6] << 8) |
                                       (rxMessage.data[7] << 16);
                    tU16 dimmVal_U16 = ((rxMessage.data[3] & 0xFF) << 0) |
                                        ((rxMessage.data[4] & 0x03) << 8);
                    for (tU8 i = 0; i < 32; i++)
                    {
                        if ((indexes_U32 >> i) & 0x01)
                        {
                            rtdp_write<uint16_t>(RTDB_DIMH_X_TXDIMMERVAL, dimmVal_U16, i);
                        }
                    }
                    break;
                }
                // message CAN_DIMMER_STATUS_MESSAGE_0 and CAN_DIMMER_STATUS_MESSAGE_1
                case (0x96):
                case (0x97):
                {
                    tU16 dimmActVal_U16[5] = {0};
                    dimmActVal_U16[0] = ((rxMessage.data[0] >> 0) & 0xFF) | ((rxMessage.data[1] & 0x03) << 8);
                    dimmActVal_U16[1] = ((rxMessage.data[1] >> 2) & 0x3F) | ((rxMessage.data[2] & 0x0F) << 6);
                    dimmActVal_U16[2] = ((rxMessage.data[2] >> 4) & 0x0F) | ((rxMessage.data[3] & 0x3F) << 4);
                    dimmActVal_U16[3] = ((rxMessage.data[3] >> 6) & 0x03) | ((rxMessage.data[4] & 0xFF) << 2);
                    dimmActVal_U16[4] = ((rxMessage.data[5] >> 0) & 0xFF) | ((rxMessage.data[6] & 0x03) << 8);

                    // each value is written on its own, so that one value out of range does not drop the others
                    tU8 firstDimmer_U8 = (0x96 == rxId) ? 0 : 5;
                    for (tU8 i = 0; i < 5; i++)
                    {
                        rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, dimmActVal_U16[i], firstDimmer_U8 + i);
                    }
                    break;
                }
                // message CAN_DMAS_COMMAND_MESSAGE
                // fallthrough
                case (0x10):    // DMAS_TU8
                case (0x11):    // DMAS_TU16
                case (0x12):    // DMAS_TU32
                case (0x13):    // DMAS_TS8
                case (0x14):    // DMAS_TS16
                case (0x15):    // DMAS_TS32
                case (0x16):    // DMAS_TF32
                case (0x17):    // DMAS_TB
                {
                    canm_saveMsg(CAN_DMAS_COMMAND_MESSAGE, &rxMessage);
                    break;
                }

                default:
                break;
            }
        }
    }
}

tCANM_X_CANMSGDATA_STR* canm_pstr_readCanMsgData(tCANM_CANMSGINDX_E MsgIndx)
{
    uint16_t rMsgIndx_U16 = 0;
    if (MsgIndx < NUM_OF_CAN_MSG)
    {
        rMsgIndx_U16 = MsgIndx;
    }
    return &canm_x_canMsgs_astr[rMsgIndx_U16];
}
/**
 * @brief Function flags the CAN message for transmission so that it will be sent
 * @param MsgIndx message that should be sent
 * @return (void)
 */
void canm_x_flagCanMsgForTx(tCANM_CANMSGINDX_E MsgIndx)
{
    tCANM_X_CANMSGDATA_STR* msgPtr_pstr = canm_pstr_readCanMsgData(MsgIndx);
    msgPtr_pstr->canRdyForTx_tB = true;
}

/**
 * @brief Function clears the flag to CAN message parsing
 * @param MsgIndx message index for which the parsing flag should be cleared
 * @return (void)
 */
void canm_x_clearFlagForCanMsgParse(tCANM_CANMSGINDX_E MsgIndx)
{
    tCANM_X_CANMSGDATA_STR* msgPtr_pstr = canm_pstr_readCanMsgData(MsgIndx);
    msgPtr_pstr->canRdyForParse_tB = false;
}