// DMAS: streaming, duplicate detection on the complete address, stream table and response queue

#include "test_helper.h"
#include <unity.h>
#include "dmas.h"
#include "mdll.h"

using namespace rtdb;

static void start(void)
{
    dmas_deinit();
    tDMAS_INITDATA_STR cfg_str = {};
    dmas_init(&cfg_str);
}

static void send_command(tDMAS_VARTYPE_E Type_E, tU8 Mode_U8, tU8 VarId_U8, tU16 VarIndex_U16, tU32 Payload_U32)
{
    // READ_REQ and STOP_READ carry the streaming interval next to the mode, the other modes carry a value
    const tB hasInterval_B = (DMAS_MODE_READ_REQ == Mode_U8) || (DMAS_MODE_STOP_READ == Mode_U8);
    tU8 data_aU8[8] = {};
    data_aU8[0] = hasInterval_B ? (tU8) (Mode_U8 | ((Payload_U32 & DMAS_CMD_INTERVAL_MASK_U8) << DMAS_CMD_INTERVAL_SHIFT_U8)) : Mode_U8;
    data_aU8[1] = VarId_U8;
    data_aU8[2] = VarIndex_U16 & 0xFF;
    data_aU8[3] = VarIndex_U16 >> 8;
    const tU32 value_U32 = hasInterval_B ? 0 : Payload_U32;
    data_aU8[4] = (value_U32 >> 0) & 0xFF;
    data_aU8[5] = (value_U32 >> 8) & 0xFF;
    data_aU8[6] = (value_U32 >> 16) & 0xFF;
    data_aU8[7] = (value_U32 >> 24) & 0xFF;
    tU32 canId_U32 = DMAS_CAN_ID_CMD_BASE + Type_E;
    dmas_canMsgParse_ev(data_aU8, &canId_U32);
    dmas_run_5ms();
}

static tDMAS_STATUS_E status_of(const tDMAS_MESSAGEDATA_STR& Frame_str)
{
    return (tDMAS_STATUS_E) (Frame_str.payload_U8[0] & DMAS_RES_STATUS_MASK_U8);
}

static tDMAS_STATUS_E command_status(tDMAS_VARTYPE_E Type_E, tU8 Mode_U8, tU8 VarId_U8, tU16 VarIndex_U16, tU32 Payload_U32)
{
    send_command(Type_E, Mode_U8, VarId_U8, VarIndex_U16, Payload_U32);
    tDMAS_MESSAGEDATA_STR frame_str = dmas_getReadyData();
    UNITY_TEST_ASSERT(frame_str.isReady_U8, __LINE__, "A response was expected");
    return status_of(frame_str);
}

// Runs the module for the given time like the main loop does and collects what it sends.
static tU32 run_for(tU32 ti_ms_Duration_U32, tDMAS_MESSAGEDATA_STR* Frames_pstr, tU32 MaxFrames_U32)
{
    tU32 nr_frames_U32 = 0;
    for (tU32 ti_ms_U32 = 0; ti_ms_U32 < ti_ms_Duration_U32; ti_ms_U32 += TEST_ti_ms_MAIN_FUNC_CYCLE_TIME_U32)
    {
        dmas_run_5ms();
        for (tU8 i_U8 = 0; i_U8 < DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8; i_U8++)
        {
            tDMAS_MESSAGEDATA_STR frame_str = dmas_getReadyData();
            if (!frame_str.isReady_U8)
            {
                break;
            }
            if (nr_frames_U32 < MaxFrames_U32)
            {
                Frames_pstr[nr_frames_U32] = frame_str;
            }
            nr_frames_U32++;
        }
    }
    return nr_frames_U32;
}

// Intervals

static void test_every_interval_streams_at_its_rate()
{
    const tU32 intervals_aU32[DMAS_NUM_OF_STREAMABLE_TIMES] = {10, 50, 100, 500, 1000, 5000};
    for (tU8 interval_U8 = 0; interval_U8 < DMAS_NUM_OF_STREAMABLE_TIMES; interval_U8++)
    {
        start();
        TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU32, DMAS_MODE_READ_REQ, RTDB_DIOM_X_INPUTSTATES, 0, interval_U8));
        TEST_ASSERT_EQUAL_UINT32(intervals_aU32[interval_U8], dmas_U32_ms_getStreamingTime((tDMAS_STREAMINGTIMETYPE_E) interval_U8));

        tDMAS_MESSAGEDATA_STR frames_astr[1100] = {};
        tU32 nr_frames_U32 = run_for(10000, frames_astr, 1100);
        TEST_ASSERT_EQUAL_UINT32(10000 / intervals_aU32[interval_U8], nr_frames_U32);
    }
}

static void test_stream_frames_follow_the_value_and_quality()
{
    start();
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 11));
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU32, DMAS_MODE_READ_REQ, RTDB_DIOM_X_INPUTSTATES, 0, DMAS_STREAM_10ms));

    tDMAS_MESSAGEDATA_STR frame_str = {};
    TEST_ASSERT_EQUAL_UINT32(1, run_for(10, &frame_str, 1));
    TEST_ASSERT_EQUAL_UINT32(11, extract_u32_from_bytes(&frame_str.payload_U8[4]));
    TEST_ASSERT_EQUAL_UINT32(0x22, frame_str.identifier_U32);
    TEST_ASSERT_EQUAL_UINT8(RTDB_QUALITY_GOOD, (frame_str.payload_U8[0] >> DMAS_RES_QUALITY_SHIFT_U8) & DMAS_RES_QUALITY_MASK_U8);

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 12, 0, RTDB_QUALITY_BAD));
    TEST_ASSERT_EQUAL_UINT32(1, run_for(10, &frame_str, 1));
    TEST_ASSERT_EQUAL_UINT32(12, extract_u32_from_bytes(&frame_str.payload_U8[4]));
    TEST_ASSERT_EQUAL_UINT8(RTDB_QUALITY_BAD, (frame_str.payload_U8[0] >> DMAS_RES_QUALITY_SHIFT_U8) & DMAS_RES_QUALITY_MASK_U8);
}

static void test_a_stream_that_cannot_be_read_sends_its_status()
{
    start();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU32, DMAS_MODE_READ_REQ, RTDB_DIOM_X_INPUTSTATES, 0, DMAS_STREAM_10ms));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdb::removeVar(RTDB_DIOM_X_INPUTSTATES));

    tDMAS_MESSAGEDATA_STR frames_astr[3] = {};
    TEST_ASSERT_EQUAL_UINT32(3, run_for(30, frames_astr, 3));
    for (const tDMAS_MESSAGEDATA_STR& frame_str : frames_astr)
    {
        TEST_ASSERT_EQUAL(DMAS_STATUS_UNAVAILABLE, status_of(frame_str));
        TEST_ASSERT_EQUAL_UINT8(RTDB_DIOM_X_INPUTSTATES, frame_str.payload_U8[1]);
    }
}

// Stream requests

static void test_starting_a_stream_answers_with_the_first_sample()
{
    start();
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 777, 9));
    send_command(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 9, DMAS_STREAM_5000ms);

    tDMAS_MESSAGEDATA_STR frame_str = dmas_getReadyData();
    TEST_ASSERT_TRUE(frame_str.isReady_U8);
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, status_of(frame_str));
    TEST_ASSERT_EQUAL_UINT8(9, frame_str.payload_U8[2]);
    TEST_ASSERT_EQUAL_UINT32(777, extract_u32_from_bytes(&frame_str.payload_U8[4]));
    TEST_ASSERT_FALSE(dmas_getReadyData().isReady_U8);
}

static void test_a_stream_that_is_refused_does_not_stream()
{
    start();
    TEST_ASSERT_EQUAL(DMAS_STATUS_INVALID_ID, command_status(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_SIZE, 0, DMAS_STREAM_10ms));
    TEST_ASSERT_EQUAL(DMAS_STATUS_INVALID_INDEX, command_status(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 32, DMAS_STREAM_10ms));
    TEST_ASSERT_EQUAL(DMAS_STATUS_TYPE_MISMATCH, command_status(DMAS_TU8, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 0, DMAS_STREAM_10ms));

    tDMAS_MESSAGEDATA_STR frame_str = {};
    TEST_ASSERT_EQUAL_UINT32(0, run_for(1000, &frame_str, 1));
}

static void test_elements_of_the_same_variable_are_streamed_separately()
{
    start();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 0, DMAS_STREAM_100ms));
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 1, DMAS_STREAM_100ms));

    tDMAS_MESSAGEDATA_STR frames_astr[40] = {};
    TEST_ASSERT_EQUAL_UINT32(2 * 10, run_for(1000, frames_astr, 40));
    tU32 nr_index0_U32 = 0;
    tU32 nr_index1_U32 = 0;
    for (tU32 i_U32 = 0; i_U32 < 20; i_U32++)
    {
        nr_index0_U32 += (0 == frames_astr[i_U32].payload_U8[2]);
        nr_index1_U32 += (1 == frames_astr[i_U32].payload_U8[2]);
    }
    TEST_ASSERT_EQUAL_UINT32(10, nr_index0_U32);
    TEST_ASSERT_EQUAL_UINT32(10, nr_index1_U32);
}

static void test_requesting_a_stream_again_changes_its_interval_and_does_not_add_one()
{
    start();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU32, DMAS_MODE_READ_REQ, RTDB_DIOM_X_INPUTSTATES, 0, DMAS_STREAM_1000ms));
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU32, DMAS_MODE_READ_REQ, RTDB_DIOM_X_INPUTSTATES, 0, DMAS_STREAM_100ms));

    tDMAS_MESSAGEDATA_STR frames_astr[40] = {};
    TEST_ASSERT_EQUAL_UINT32(10, run_for(1000, frames_astr, 40));   // one stream at the new interval
}

static void test_stop_removes_only_the_stream_with_the_same_complete_address()
{
    start();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 0, DMAS_STREAM_100ms));
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 1, DMAS_STREAM_100ms));
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU32, DMAS_MODE_READ_REQ, RTDB_DIOM_X_INPUTSTATES, 0, DMAS_STREAM_100ms));

    // other index, other variable and other type do not match
    TEST_ASSERT_EQUAL(DMAS_STATUS_STREAM_NOT_FOUND, command_status(DMAS_TU16, DMAS_MODE_STOP_READ, RTDB_CANM_X_RXACTDIMMVAL, 2, 0));
    TEST_ASSERT_EQUAL(DMAS_STATUS_STREAM_NOT_FOUND, command_status(DMAS_TU16, DMAS_MODE_STOP_READ, RTDB_CANM_X_RXACTDIMMVAL + 1, 0, 0));
    TEST_ASSERT_EQUAL(DMAS_STATUS_STREAM_NOT_FOUND, command_status(DMAS_TU8, DMAS_MODE_STOP_READ, RTDB_CANM_X_RXACTDIMMVAL, 0, 0));

    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU16, DMAS_MODE_STOP_READ, RTDB_CANM_X_RXACTDIMMVAL, 1, 0));

    tDMAS_MESSAGEDATA_STR frames_astr[40] = {};
    TEST_ASSERT_EQUAL_UINT32(2 * 10, run_for(1000, frames_astr, 40));
    for (tU32 i_U32 = 0; i_U32 < 20; i_U32++)
    {
        const bool isIndex0_B = (RTDB_CANM_X_RXACTDIMMVAL == frames_astr[i_U32].payload_U8[1]) && (0 == frames_astr[i_U32].payload_U8[2]);
        const bool isInputStates_B = (RTDB_DIOM_X_INPUTSTATES == frames_astr[i_U32].payload_U8[1]);
        TEST_ASSERT_TRUE(isIndex0_B || isInputStates_B);
    }
}

static void test_stopping_a_stream_that_does_not_exist_is_answered_and_stopping_twice_too()
{
    start();
    TEST_ASSERT_EQUAL(DMAS_STATUS_STREAM_NOT_FOUND, command_status(DMAS_TU32, DMAS_MODE_STOP_READ, RTDB_DIOM_X_INPUTSTATES, 0, 0));

    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU32, DMAS_MODE_READ_REQ, RTDB_DIOM_X_INPUTSTATES, 0, DMAS_STREAM_100ms));
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU32, DMAS_MODE_STOP_READ, RTDB_DIOM_X_INPUTSTATES, 0, 0));
    TEST_ASSERT_EQUAL(DMAS_STATUS_STREAM_NOT_FOUND, command_status(DMAS_TU32, DMAS_MODE_STOP_READ, RTDB_DIOM_X_INPUTSTATES, 0, 0));

    tDMAS_MESSAGEDATA_STR frame_str = {};
    TEST_ASSERT_EQUAL_UINT32(0, run_for(1000, &frame_str, 1));
}

static void test_stopping_works_for_a_stream_whose_variable_is_gone()
{
    start();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU32, DMAS_MODE_READ_REQ, RTDB_DIOM_X_INPUTSTATES, 0, DMAS_STREAM_100ms));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdb::removeVar(RTDB_DIOM_X_INPUTSTATES));
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU32, DMAS_MODE_STOP_READ, RTDB_DIOM_X_INPUTSTATES, 0, 0));

    tDMAS_MESSAGEDATA_STR frame_str = {};
    TEST_ASSERT_EQUAL_UINT32(0, run_for(1000, &frame_str, 1));
}

// Stream table

static void test_stream_table_holds_the_maximum_and_frees_places_when_streams_stop()
{
    start();
    for (tU8 index_U8 = 0; index_U8 < DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8; index_U8++)
    {
        TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, index_U8, DMAS_STREAM_1000ms));
    }
    TEST_ASSERT_EQUAL(DMAS_STATUS_STREAM_TABLE_FULL, command_status(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 20, DMAS_STREAM_1000ms));

    // an element that is streamed already can still get a new interval
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 3, DMAS_STREAM_100ms));

    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU16, DMAS_MODE_STOP_READ, RTDB_CANM_X_RXACTDIMMVAL, 7, 0));
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 20, DMAS_STREAM_1000ms));
    TEST_ASSERT_EQUAL(DMAS_STATUS_STREAM_TABLE_FULL, command_status(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 21, DMAS_STREAM_1000ms));
}

static void test_a_full_stream_table_streams_all_of_its_entries()
{
    start();
    for (tU8 index_U8 = 0; index_U8 < DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8; index_U8++)
    {
        TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, index_U8, DMAS_STREAM_1000ms));
    }

    tDMAS_MESSAGEDATA_STR frames_astr[DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8] = {};
    TEST_ASSERT_EQUAL_UINT32(DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8, run_for(1000, frames_astr, DMAS_MAX_NUM_OF_STREAMABLE_VARS_U8));
    tU32 seen_U32 = 0;
    for (const tDMAS_MESSAGEDATA_STR& frame_str : frames_astr)
    {
        seen_U32 |= (1u << frame_str.payload_U8[2]);
    }
    TEST_ASSERT_EQUAL_HEX32(0xFFFF, seen_U32);
}

// Response queue

static void test_responses_are_sent_before_streams_and_in_order()
{
    start();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, command_status(DMAS_TU32, DMAS_MODE_READ_REQ, RTDB_DIOM_X_INPUTSTATES, 0, DMAS_STREAM_10ms));
    tDMAS_MESSAGEDATA_STR frame_str = {};
    dmas_run_5ms();     // the stream is due now and stays due until it is collected
    dmas_run_5ms();

    // two commands whose responses are not collected before the next command
    send_command(DMAS_TU16, DMAS_MODE_WRITE, RTDB_CANM_X_RXACTDIMMVAL, 1, 111);
    send_command(DMAS_TU16, DMAS_MODE_WRITE, RTDB_CANM_X_RXACTDIMMVAL, 2, 222);

    frame_str = dmas_getReadyData();
    TEST_ASSERT_EQUAL_UINT8(RTDB_CANM_X_RXACTDIMMVAL, frame_str.payload_U8[1]);
    TEST_ASSERT_EQUAL_UINT8(1, frame_str.payload_U8[2]);
    frame_str = dmas_getReadyData();
    TEST_ASSERT_EQUAL_UINT8(RTDB_CANM_X_RXACTDIMMVAL, frame_str.payload_U8[1]);
    TEST_ASSERT_EQUAL_UINT8(2, frame_str.payload_U8[2]);
    frame_str = dmas_getReadyData();
    TEST_ASSERT_EQUAL_UINT8(RTDB_DIOM_X_INPUTSTATES, frame_str.payload_U8[1]);
}

static void test_responses_that_do_not_fit_are_dropped_and_reported()
{
    start();
    for (tU8 i_U8 = 0; i_U8 < DMAS_NUM_OF_RESPONSES_U8 + 2; i_U8++)
    {
        send_command(DMAS_TU16, DMAS_MODE_WRITE, RTDB_CANM_X_RXACTDIMMVAL, i_U8, 100 + i_U8);
    }

    tTEST_ERRHREPORT_STR report_str = test_errh_getReport(0);
    TEST_ASSERT_EQUAL_UINT32(2, test_errh_getReportCount());
    TEST_ASSERT_EQUAL(ERRH_WARNING, report_str.level_E);
    TEST_ASSERT_EQUAL_UINT32(ERRID_DMAS_RUN_RESPONSE_QUEUE_FULL, report_str.errorId_U32);

    // the oldest responses are kept, in order
    for (tU8 i_U8 = 0; i_U8 < DMAS_NUM_OF_RESPONSES_U8; i_U8++)
    {
        tDMAS_MESSAGEDATA_STR frame_str = dmas_getReadyData();
        TEST_ASSERT_TRUE(frame_str.isReady_U8);
        TEST_ASSERT_EQUAL_UINT8(i_U8, frame_str.payload_U8[2]);
    }
    TEST_ASSERT_FALSE(dmas_getReadyData().isReady_U8);

    // all writes were still done
    TEST_ASSERT_EQUAL_UINT16(109, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, DMAS_NUM_OF_RESPONSES_U8 + 1));
}

static void test_nothing_is_ready_without_commands_and_streams()
{
    start();
    tDMAS_MESSAGEDATA_STR frame_str = dmas_getReadyData();
    TEST_ASSERT_FALSE(frame_str.isReady_U8);
    TEST_ASSERT_EQUAL_UINT32(0, run_for(5000, &frame_str, 1));
}

int main(int argc, char** argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_every_interval_streams_at_its_rate);
    RUN_TEST(test_stream_frames_follow_the_value_and_quality);
    RUN_TEST(test_a_stream_that_cannot_be_read_sends_its_status);
    RUN_TEST(test_starting_a_stream_answers_with_the_first_sample);
    RUN_TEST(test_a_stream_that_is_refused_does_not_stream);
    RUN_TEST(test_elements_of_the_same_variable_are_streamed_separately);
    RUN_TEST(test_requesting_a_stream_again_changes_its_interval_and_does_not_add_one);
    RUN_TEST(test_stop_removes_only_the_stream_with_the_same_complete_address);
    RUN_TEST(test_stopping_a_stream_that_does_not_exist_is_answered_and_stopping_twice_too);
    RUN_TEST(test_stopping_works_for_a_stream_whose_variable_is_gone);
    RUN_TEST(test_stream_table_holds_the_maximum_and_frees_places_when_streams_stop);
    RUN_TEST(test_a_full_stream_table_streams_all_of_its_entries);
    RUN_TEST(test_responses_are_sent_before_streams_and_in_order);
    RUN_TEST(test_responses_that_do_not_fit_are_dropped_and_reported);
    RUN_TEST(test_nothing_is_ready_without_commands_and_streams);
    UNITY_END();
    return 0;
}
