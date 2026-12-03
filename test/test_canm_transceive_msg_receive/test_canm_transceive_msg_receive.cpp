#include "test_helper.h"
#include <unity.h>
#include "canm.h"
#include "rtdp.h"
#include "mdll.h"
#include <vector>

using namespace std;
using namespace rtdb;

static vector<tCANM_MSG> toReceive = {};

static tB send(const tCANM_MSG* msg) { return NO_ERROR; }

// hands out one message per call and reports an error (nothing to receive) when there is none
static tB receive(tCANM_MSG* msg)
{
    if (toReceive.empty())
    {
        return ERROR;
    }
    *msg = toReceive.front();
    toReceive.erase(toReceive.begin());
    return NO_ERROR;
}

static void init_canm()
{
    static tCANM_INITDATA_STR canmInitCfg_str = {
        .ti_ms_taskDelay_U32 = TEST_ti_ms_MAIN_FUNC_CYCLE_TIME_U32,
        .canm_send_callback = send,
        .canm_receive_callback = receive,
    };
    static tB initialized_B = false;
    if (!initialized_B)
    {
        canm_init(&canmInitCfg_str);
        initialized_B = true;
    }
    toReceive.clear();
}

static void receive_message(tU32 id, const tU8 (&data)[8])
{
    tCANM_MSG msg = {};
    msg.identifier = id;
    msg.data_length_code = 8;
    for (tU8 i = 0; i < 8; i++)
    {
        msg.data[i] = data[i];
    }
    toReceive.push_back(msg);
    canm_transceive_run_5ms();
}

static void test_relay_invert_requests_are_stored_as_bits()
{
    init_canm();
    const tU8 low_aU8[8] = {0x01, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0xC0};     // relays 0, 15, 62, 63
    const tU8 high_aU8[8] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80};    // relays 65, 127
    receive_message(0x100, low_aU8);
    receive_message(0x101, high_aU8);

    bool requests_aB[128] = {};
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_readArray<bool>(RTDB_CANM_S_RXRELAYINVERTREQ, requests_aB, 128));
    for (tU32 relay = 0; relay < 128; relay++)
    {
        const bool expected = (0 == relay) || (15 == relay) || (62 == relay) || (63 == relay) || (65 == relay) || (127 == relay);
        UNITY_TEST_ASSERT_EQUAL_UINT8(expected, requests_aB[relay], __LINE__, errorline("Invert request of relay %u is wrong", relay));
    }
    TEST_ASSERT_EQUAL(RTDB_QUALITY_GOOD, rtdp_getQuality(RTDB_CANM_S_RXRELAYINVERTREQ));
    test_errh_isLastErrorAsExpected(noErrorCode);
}

static void test_dimmer_command_sets_the_value_of_every_selected_channel()
{
    init_canm();
    // value 0x2A5 = 677 for channels 0, 9 and 23
    const tU8 data_aU8[8] = {0x00, 0x00, 0x00, 0xA5, 0x02, 0x01 | 0x00, 0x02, 0x80};
    receive_message(0x95, data_aU8);

    for (tU8 channel = 0; channel < 32; channel++)
    {
        const bool selected = (0 == channel) || (9 == channel) || (23 == channel);
        UNITY_TEST_ASSERT_EQUAL_UINT16(selected ? 677 : 0, rtdp_read<uint16_t>(RTDB_DIMH_X_TXDIMMERVAL, channel), __LINE__,
            errorline("Dimmer value of channel %u is wrong", channel));
    }
    test_errh_isLastErrorAsExpected(noErrorCode);
}

static void test_dimmer_status_messages_set_the_actual_values_of_ten_channels()
{
    init_canm();
    // five 10 bit values in 7 bytes: 100, 200, 300, 400, 500
    tU8 data_aU8[8] = {};
    const tU16 values[5] = {100, 200, 300, 400, 500};
    data_aU8[0] = (values[0] >> 0) & 0xFF;
    data_aU8[1] = ((values[0] >> 8) & 0x03) | ((values[1] & 0x3F) << 2);
    data_aU8[2] = ((values[1] >> 6) & 0x0F) | ((values[2] & 0x0F) << 4);
    data_aU8[3] = ((values[2] >> 4) & 0x3F) | ((values[3] & 0x03) << 6);
    data_aU8[4] = (values[3] >> 2) & 0xFF;
    data_aU8[5] = (values[4] >> 0) & 0xFF;
    data_aU8[6] = (values[4] >> 8) & 0x03;

    receive_message(0x96, data_aU8);
    for (tU8 i = 0; i < 5; i++)
    {
        TEST_ASSERT_EQUAL_UINT16(values[i], rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, i));
        TEST_ASSERT_EQUAL_UINT16(0, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 5 + i));
    }

    receive_message(0x97, data_aU8);
    for (tU8 i = 0; i < 5; i++)
    {
        TEST_ASSERT_EQUAL_UINT16(values[i], rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 5 + i));
    }
    TEST_ASSERT_EQUAL(RTDB_QUALITY_GOOD, rtdp_getQuality(RTDB_CANM_X_RXACTDIMMVAL));
    test_errh_isLastErrorAsExpected(noErrorCode);
}

static void test_one_dimmer_value_out_of_range_does_not_drop_the_others()
{
    init_canm();
    // the first value is 1023 which is above the limit of 1000, the rest are 1, 2, 3, 4
    tU8 data_aU8[8] = {};
    const tU16 values[5] = {1023, 1, 2, 3, 4};
    data_aU8[0] = (values[0] >> 0) & 0xFF;
    data_aU8[1] = ((values[0] >> 8) & 0x03) | ((values[1] & 0x3F) << 2);
    data_aU8[2] = ((values[1] >> 6) & 0x0F) | ((values[2] & 0x0F) << 4);
    data_aU8[3] = ((values[2] >> 4) & 0x3F) | ((values[3] & 0x03) << 6);
    data_aU8[4] = (values[3] >> 2) & 0xFF;
    data_aU8[5] = (values[4] >> 0) & 0xFF;
    data_aU8[6] = (values[4] >> 8) & 0x03;

    receive_message(0x96, data_aU8);
    TEST_ASSERT_EQUAL_UINT16(0, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));
    for (tU8 i = 1; i < 5; i++)
    {
        TEST_ASSERT_EQUAL_UINT16(values[i], rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, i));
    }
    TEST_ASSERT_EQUAL(ERRH_WARNING, test_errh_getReport(0).level_E);
    TEST_ASSERT_EQUAL_UINT32(ERRID_RTDB_LIBRARY_BASE +
                             (RTDP_API_RTDB_SETVAR_U32 - RTDP_API_RTDB_UNKNOWN_U32) * RTDP_DIAG_ERROR_STRIDE_U32 +
                             RTDB_ERR_VALUE_OUT_OF_RANGE, test_errh_getReport(0).errorId_U32);
}

static void test_dmas_command_ids_are_passed_on_to_dmas()
{
    init_canm();
    const tU8 data_aU8[8] = {0x02, 0x0A, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00};

    for (tU32 id = 0x10; id <= 0x17; id++)
    {
        canm_x_clearFlagForCanMsgParse(CAN_DMAS_COMMAND_MESSAGE);
        receive_message(id, data_aU8);
        tCANM_X_CANMSGDATA_STR* msg_pstr = canm_pstr_readCanMsgData(CAN_DMAS_COMMAND_MESSAGE);
        UNITY_TEST_ASSERT_EQUAL_UINT8(1, msg_pstr->canRdyForParse_tB, __LINE__, errorline("DMAS command 0x%x was not passed on", id));
        UNITY_TEST_ASSERT_EQUAL_UINT32(id, msg_pstr->canMsg_str.identifier, __LINE__, "Wrong CAN ID was saved");
        UNITY_TEST_ASSERT_EQUAL_UINT8_ARRAY(data_aU8, msg_pstr->canMsg_str.data, 8, __LINE__, "Wrong data was saved");
    }
}

static void test_ids_that_are_not_commands_are_ignored()
{
    init_canm();
    const tU8 data_aU8[8] = {0x02, 0x0A, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00};
    const tU32 ids[] = {0x0F, 0x18, 0x20, 0x99, 0x200};

    canm_x_clearFlagForCanMsgParse(CAN_DMAS_COMMAND_MESSAGE);
    for (tU32 id : ids)
    {
        receive_message(id, data_aU8);
        UNITY_TEST_ASSERT_EQUAL_UINT8(0, canm_pstr_readCanMsgData(CAN_DMAS_COMMAND_MESSAGE)->canRdyForParse_tB, __LINE__,
            errorline("ID 0x%x was passed on to DMAS", id));
    }
    test_errh_isLastErrorAsExpected(noErrorCode);
}

int main(int argc, char** argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_relay_invert_requests_are_stored_as_bits);
    RUN_TEST(test_dimmer_command_sets_the_value_of_every_selected_channel);
    RUN_TEST(test_dimmer_status_messages_set_the_actual_values_of_ten_channels);
    RUN_TEST(test_one_dimmer_value_out_of_range_does_not_drop_the_others);
    RUN_TEST(test_dmas_command_ids_are_passed_on_to_dmas);
    RUN_TEST(test_ids_that_are_not_commands_are_ignored);
    UNITY_END();
    return 0;
}
