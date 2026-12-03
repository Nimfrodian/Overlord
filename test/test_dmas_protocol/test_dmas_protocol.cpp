// DMAS: command parsing, response encoding, writes, overrides and error responses for every value type

#include "test_helper.h"
#include <unity.h>
#include "dmas.h"
#include "mdll.h"
#include <cstring>

using namespace rtdb;

typedef struct
{
    tDMAS_STATUS_E status_E;
    tU8 quality_U8;
    tB overridden_B;
    tU8 varId_U8;
    tU16 varIndex_U16;
    tU32 raw_U32;
    tU32 identifier_U32;
} tTEST_RESPONSE_STR;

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

static tTEST_RESPONSE_STR decode(const tDMAS_MESSAGEDATA_STR& Frame_str)
{
    tTEST_RESPONSE_STR response_str = {};
    response_str.status_E = (tDMAS_STATUS_E) (Frame_str.payload_U8[0] & DMAS_RES_STATUS_MASK_U8);
    response_str.quality_U8 = (Frame_str.payload_U8[0] >> DMAS_RES_QUALITY_SHIFT_U8) & DMAS_RES_QUALITY_MASK_U8;
    response_str.overridden_B = (Frame_str.payload_U8[0] & DMAS_RES_OVERRIDDEN_FLAG_U8) ? true : false;
    response_str.varId_U8 = Frame_str.payload_U8[1];
    response_str.varIndex_U16 = Frame_str.payload_U8[2] | (Frame_str.payload_U8[3] << 8);
    response_str.raw_U32 = extract_u32_from_bytes(&Frame_str.payload_U8[4]);
    response_str.identifier_U32 = Frame_str.identifier_U32;
    return response_str;
}

static tTEST_RESPONSE_STR expect_response(void)
{
    tDMAS_MESSAGEDATA_STR frame_str = dmas_getReadyData();
    UNITY_TEST_ASSERT(frame_str.isReady_U8, __LINE__, "A response was expected");
    return decode(frame_str);
}

static void expect_no_response(void)
{
    UNITY_TEST_ASSERT(!dmas_getReadyData().isReady_U8, __LINE__, "No response was expected");
}

static void expect_error_report(tU32 Index_U32, tERRH_ERRORTYPE_E Level_E, tU32 ApiId_U32, tU32 ErrorId_U32)
{
    tTEST_ERRHREPORT_STR report_str = test_errh_getReport(Index_U32);
    UNITY_TEST_ASSERT_EQUAL_UINT32(Level_E, report_str.level_E, __LINE__, "Wrong error level");
    UNITY_TEST_ASSERT_EQUAL_UINT32(MODULE_DMAS, report_str.moduleId_U32, __LINE__, "Wrong module");
    UNITY_TEST_ASSERT_EQUAL_UINT32(ApiId_U32, report_str.apiId_U32, __LINE__, "Wrong API ID");
    UNITY_TEST_ASSERT_EQUAL_UINT32(ErrorId_U32, report_str.errorId_U32, __LINE__, "Wrong error ID");
}

// Reads a value of every type and checks the frame byte by byte

static void test_response_frame_layout()
{
    start();
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 0xCAFEBABE));

    send_command(DMAS_TU32, DMAS_MODE_READ_REQ, RTDB_DIOM_X_INPUTSTATES, 0, DMAS_STREAM_1000ms);
    tDMAS_MESSAGEDATA_STR frame_str = dmas_getReadyData();

    TEST_ASSERT_TRUE(frame_str.isReady_U8);
    TEST_ASSERT_EQUAL_UINT32(0x22, frame_str.identifier_U32);     // 0x20 + DMAS_TU32
    const tU8 expected_aU8[8] = {
        (RTDB_QUALITY_GOOD << 4) | DMAS_STATUS_OK,   // status, quality, not overridden
        RTDB_DIOM_X_INPUTSTATES,                     // variable ID
        0x00, 0x00,                                  // index
        0xBE, 0xBA, 0xFE, 0xCA,                      // value, little endian
    };
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected_aU8, frame_str.payload_U8, 8);
}

template<typename T>
static void configure_as(rtdb_id_t Id, T Default, T Min, T Max, uint32_t Size)
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdb::configVar<T>(Id, Default, Min, Max, Size, "", "test", RTDB_QUALITY_GOOD));
}

template<typename T>
static void check_read_of_type(tDMAS_VARTYPE_E DmasType_E, rtdb_id_t Id, tU16 Index_U16, T Value, tU32 ExpectedRaw_U32)
{
    start();
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<T>(Id, Value, Index_U16));

    send_command(DmasType_E, DMAS_MODE_READ_REQ, Id, Index_U16, DMAS_STREAM_100ms);
    tTEST_RESPONSE_STR response_str = expect_response();

    TEST_ASSERT_EQUAL_UINT32(DMAS_CAN_ID_RES_BASE + DmasType_E, response_str.identifier_U32);
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, response_str.status_E);
    TEST_ASSERT_EQUAL_UINT8(Id, response_str.varId_U8);
    TEST_ASSERT_EQUAL_UINT16(Index_U16, response_str.varIndex_U16);
    TEST_ASSERT_EQUAL_HEX32(ExpectedRaw_U32, response_str.raw_U32);
}

static void test_value_of_every_type_is_encoded_in_the_response()
{
    check_read_of_type<uint8_t>(DMAS_TU8, RTDB_MBCM_X_ACTUALRELAYSTATES, 3, 0xA5, 0x000000A5);
    check_read_of_type<uint16_t>(DMAS_TU16, RTDB_CANM_X_RXACTDIMMVAL, 7, 321, 0x00000141);
    check_read_of_type<uint32_t>(DMAS_TU32, RTDB_DIOM_X_INPUTSTATES, 0, 0xCAFEBABE, 0xCAFEBABE);
    check_read_of_type<float>(DMAS_TF32, RTDB_MBCM_X_SDM120MREADINGS_3, 20, 12.5f, 0x41480000);
    check_read_of_type<bool>(DMAS_TB, RTDB_CANM_S_TXGPIOSTATES, 31, true, 0x00000001);

    // signed types are not used by the schema, so a variable gets the type for the test
    configure_as<int8_t>(RTDB_CANM_X_RXACTDIMMVAL, 0, -100, 100, 4);
    check_read_of_type<int8_t>(DMAS_TS8, RTDB_CANM_X_RXACTDIMMVAL, 2, -5, 0x000000FB);
    configure_as<int16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0, -1000, 1000, 4);
    check_read_of_type<int16_t>(DMAS_TS16, RTDB_CANM_X_RXACTDIMMVAL, 2, -300, 0x0000FED4);
    configure_as<int32_t>(RTDB_CANM_X_RXACTDIMMVAL, 0, -1000000, 1000000, 4);
    check_read_of_type<int32_t>(DMAS_TS32, RTDB_CANM_X_RXACTDIMMVAL, 2, -100000, 0xFFFE7960);
}

// Writes

template<typename T>
static void check_write_of_type(tDMAS_VARTYPE_E DmasType_E, rtdb_id_t Id, tU16 Index_U16, tU32 Raw_U32, T ExpectedValue)
{
    start();
    send_command(DmasType_E, DMAS_MODE_WRITE, Id, Index_U16, Raw_U32);

    tTEST_RESPONSE_STR response_str = expect_response();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, response_str.status_E);
    TEST_ASSERT_EQUAL_UINT32(DMAS_CAN_ID_RES_BASE + DmasType_E, response_str.identifier_U32);
    TEST_ASSERT_EQUAL_UINT8(Id, response_str.varId_U8);
    TEST_ASSERT_EQUAL_UINT16(Index_U16, response_str.varIndex_U16);
    TEST_ASSERT_EQUAL(RTDB_QUALITY_GOOD, response_str.quality_U8);
    TEST_ASSERT_FALSE(response_str.overridden_B);

    T written = rtdp_read<T>(Id, Index_U16);
    TEST_ASSERT_TRUE(ExpectedValue == written);
    expect_no_response();
}

static void test_write_of_every_type()
{
    check_write_of_type<uint8_t>(DMAS_TU8, RTDB_MBCM_X_ACTUALRELAYSTATES, 15, 0x5A, 0x5A);
    check_write_of_type<uint16_t>(DMAS_TU16, RTDB_CANM_X_RXACTDIMMVAL, 31, 999, 999);
    check_write_of_type<uint32_t>(DMAS_TU32, RTDB_DIOM_X_INPUTSTATES, 0, 0x12345678, 0x12345678);
    check_write_of_type<float>(DMAS_TF32, RTDB_MBCM_X_SDM120MREADINGS_19, 0, 0x40490FDB, 3.14159274f);   // float bits, not a number
    check_write_of_type<bool>(DMAS_TB, RTDB_CANM_S_TXRELAYSTATES, 127, 1, true);

    start();
    configure_as<int8_t>(RTDB_CANM_X_RXACTDIMMVAL, 0, -100, 100, 4);
    check_write_of_type<int8_t>(DMAS_TS8, RTDB_CANM_X_RXACTDIMMVAL, 1, 0xFB, -5);
    configure_as<int16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0, -1000, 1000, 4);
    check_write_of_type<int16_t>(DMAS_TS16, RTDB_CANM_X_RXACTDIMMVAL, 1, 0xFED4, -300);
    configure_as<int32_t>(RTDB_CANM_X_RXACTDIMMVAL, 0, -1000000, 1000000, 4);
    check_write_of_type<int32_t>(DMAS_TS32, RTDB_CANM_X_RXACTDIMMVAL, 1, 0xFFFE7960, -100000);
}

static void test_bytes_above_the_size_of_the_type_are_ignored()
{
    start();
    send_command(DMAS_TU8, DMAS_MODE_WRITE, RTDB_MBCM_X_ACTUALRELAYSTATES, 0, 0xFFFFFF07);
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, expect_response().status_E);
    TEST_ASSERT_EQUAL_UINT8(0x07, rtdp_read<uint8_t>(RTDB_MBCM_X_ACTUALRELAYSTATES, 0));
}

static void test_write_response_carries_the_value_that_was_written()
{
    start();
    send_command(DMAS_TU16, DMAS_MODE_WRITE, RTDB_CANM_X_RXACTDIMMVAL, 4, 250);
    tTEST_RESPONSE_STR response_str = expect_response();
    TEST_ASSERT_EQUAL_UINT32(250, response_str.raw_U32);
}

static void test_value_outside_the_limits_is_refused_and_not_written()
{
    start();
    send_command(DMAS_TU16, DMAS_MODE_WRITE, RTDB_CANM_X_RXACTDIMMVAL, 4, 1001);
    tTEST_RESPONSE_STR response_str = expect_response();
    TEST_ASSERT_EQUAL(DMAS_STATUS_VALUE_OUT_OF_RANGE, response_str.status_E);
    TEST_ASSERT_EQUAL_UINT32(0, response_str.raw_U32);
    TEST_ASSERT_EQUAL_UINT16(0, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 4));

    send_command(DMAS_TB, DMAS_MODE_WRITE, RTDB_CANM_S_TXGPIOSTATES, 0, 2);
    TEST_ASSERT_EQUAL(DMAS_STATUS_VALUE_OUT_OF_RANGE, expect_response().status_E);
    TEST_ASSERT_FALSE(rtdp_read<bool>(RTDB_CANM_S_TXGPIOSTATES, 0));

    send_command(DMAS_TU32, DMAS_MODE_WRITE, RTDB_DIOM_TI_US_TASKTIME, 0, 5);   // minimum of this variable is 10
    TEST_ASSERT_EQUAL(DMAS_STATUS_VALUE_OUT_OF_RANGE, expect_response().status_E);
    TEST_ASSERT_EQUAL_UINT32(500, rtdp_read<uint32_t>(RTDB_DIOM_TI_US_TASKTIME));
}

// Address errors are answered with the address that was sent

static void test_invalid_address_is_answered_with_a_status()
{
    start();

    send_command(DMAS_TU8, DMAS_MODE_WRITE, RTDB_SIZE, 0, 1);
    tTEST_RESPONSE_STR response_str = expect_response();
    TEST_ASSERT_EQUAL(DMAS_STATUS_INVALID_ID, response_str.status_E);
    TEST_ASSERT_EQUAL_UINT8(RTDB_SIZE, response_str.varId_U8);

    send_command(DMAS_TU8, DMAS_MODE_WRITE, 0xFF, 0, 1);
    TEST_ASSERT_EQUAL(DMAS_STATUS_INVALID_ID, expect_response().status_E);

    send_command(DMAS_TU8, DMAS_MODE_WRITE, RTDB_MBCM_X_ACTUALRELAYSTATES, 16, 1);
    response_str = expect_response();
    TEST_ASSERT_EQUAL(DMAS_STATUS_INVALID_INDEX, response_str.status_E);
    TEST_ASSERT_EQUAL_UINT16(16, response_str.varIndex_U16);

    send_command(DMAS_TU8, DMAS_MODE_WRITE, RTDB_MBCM_X_ACTUALRELAYSTATES, 0x0100, 1);     // the high byte of the index counts
    response_str = expect_response();
    TEST_ASSERT_EQUAL(DMAS_STATUS_INVALID_INDEX, response_str.status_E);
    TEST_ASSERT_EQUAL_UINT16(0x0100, response_str.varIndex_U16);

    send_command(DMAS_TU16, DMAS_MODE_WRITE, RTDB_MBCM_X_ACTUALRELAYSTATES, 0, 1);         // variable is 8 bit
    TEST_ASSERT_EQUAL(DMAS_STATUS_TYPE_MISMATCH, expect_response().status_E);
    send_command(DMAS_TF32, DMAS_MODE_WRITE, RTDB_DIOM_X_INPUTSTATES, 0, 1);
    TEST_ASSERT_EQUAL(DMAS_STATUS_TYPE_MISMATCH, expect_response().status_E);
    send_command(DMAS_TS32, DMAS_MODE_WRITE, RTDB_DIOM_X_INPUTSTATES, 0, 1);               // same size, other sign
    TEST_ASSERT_EQUAL(DMAS_STATUS_TYPE_MISMATCH, expect_response().status_E);

    TEST_ASSERT_EQUAL_UINT8(0, rtdp_read<uint8_t>(RTDB_MBCM_X_ACTUALRELAYSTATES, 0));
}

static void test_all_modes_check_the_address()
{
    start();
    const tU8 modes_aU8[] = {DMAS_MODE_READ_REQ, DMAS_MODE_WRITE, DMAS_MODE_OVERRIDE, DMAS_MODE_RELEASE_OVERRIDE};
    for (tU8 mode_U8 : modes_aU8)
    {
        send_command(DMAS_TU8, mode_U8, RTDB_SIZE, 0, DMAS_STREAM_100ms);
        TEST_ASSERT_EQUAL(DMAS_STATUS_INVALID_ID, expect_response().status_E);
        send_command(DMAS_TU8, mode_U8, RTDB_MBCM_X_ACTUALRELAYSTATES, 99, DMAS_STREAM_100ms);
        TEST_ASSERT_EQUAL(DMAS_STATUS_INVALID_INDEX, expect_response().status_E);
        send_command(DMAS_TU32, mode_U8, RTDB_MBCM_X_ACTUALRELAYSTATES, 0, DMAS_STREAM_100ms);
        TEST_ASSERT_EQUAL(DMAS_STATUS_TYPE_MISMATCH, expect_response().status_E);
    }
}

static void test_unavailable_corrupted_and_busy_variables_are_reported()
{
    start();

    TEST_ASSERT_EQUAL(RTDB_OK, rtdb::removeVar(RTDB_DIOM_X_INPUTSTATES));
    send_command(DMAS_TU32, DMAS_MODE_WRITE, RTDB_DIOM_X_INPUTSTATES, 0, 1);
    TEST_ASSERT_EQUAL(DMAS_STATUS_UNAVAILABLE, expect_response().status_E);

    static_cast<uint8_t*>(rtdb_vars[RTDB_MBCM_X_ACTUALRELAYSTATES].data)[0] = 77;      // changed behind the CRC's back
    send_command(DMAS_TU8, DMAS_MODE_WRITE, RTDB_MBCM_X_ACTUALRELAYSTATES, 0, 1);
    TEST_ASSERT_EQUAL(DMAS_STATUS_CRC_ERROR, expect_response().status_E);
    // after the report the variable is usable again but marked bad
    send_command(DMAS_TU8, DMAS_MODE_READ_REQ, RTDB_MBCM_X_ACTUALRELAYSTATES, 0, DMAS_STREAM_100ms);
    tTEST_RESPONSE_STR response_str = expect_response();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, response_str.status_E);
    TEST_ASSERT_EQUAL(RTDB_QUALITY_BAD, response_str.quality_U8);

    test_rtdp_setLockFails(true);
    send_command(DMAS_TU16, DMAS_MODE_WRITE, RTDB_CANM_X_RXACTDIMMVAL, 0, 1);
    TEST_ASSERT_EQUAL(DMAS_STATUS_UNAVAILABLE, expect_response().status_E);
    test_rtdp_setLockFails(false);
}

static void test_database_that_is_not_initialized_is_unavailable()
{
    start();
    test_rtdp_deinit();
    send_command(DMAS_TU32, DMAS_MODE_WRITE, RTDB_DIOM_X_INPUTSTATES, 0, 1);
    TEST_ASSERT_EQUAL(DMAS_STATUS_UNAVAILABLE, expect_response().status_E);
}

// Quality and override flags

static void test_quality_is_reported()
{
    start();
    const rtdb_quality_t qualities_aE[] = {RTDB_QUALITY_UNRELIABLE, RTDB_QUALITY_BAD, RTDB_QUALITY_GOOD};
    for (rtdb_quality_t quality_E : qualities_aE)
    {
        TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 1, 0, quality_E));
        send_command(DMAS_TU32, DMAS_MODE_READ_REQ, RTDB_DIOM_X_INPUTSTATES, 0, DMAS_STREAM_100ms);
        TEST_ASSERT_EQUAL(quality_E, expect_response().quality_U8);
    }
}

static void test_override_sets_the_value_and_flags_the_response()
{
    start();
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 100, 3));

    send_command(DMAS_TU16, DMAS_MODE_OVERRIDE, RTDB_CANM_X_RXACTDIMMVAL, 3, 600);
    tTEST_RESPONSE_STR response_str = expect_response();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, response_str.status_E);
    TEST_ASSERT_TRUE(response_str.overridden_B);
    TEST_ASSERT_EQUAL(RTDB_QUALITY_GOOD, response_str.quality_U8);
    TEST_ASSERT_EQUAL_UINT32(600, response_str.raw_U32);
    TEST_ASSERT_EQUAL_UINT16(600, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 3));

    // the program cannot change it, and every response keeps saying so
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 200, 3));
    send_command(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 3, DMAS_STREAM_100ms);
    response_str = expect_response();
    TEST_ASSERT_TRUE(response_str.overridden_B);
    TEST_ASSERT_EQUAL_UINT32(600, response_str.raw_U32);
}

static void test_release_gives_the_variable_back_to_the_program()
{
    start();
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 100, 3));
    send_command(DMAS_TU16, DMAS_MODE_OVERRIDE, RTDB_CANM_X_RXACTDIMMVAL, 3, 600);
    expect_response();
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 200, 3));

    send_command(DMAS_TU16, DMAS_MODE_RELEASE_OVERRIDE, RTDB_CANM_X_RXACTDIMMVAL, 3, 0);
    tTEST_RESPONSE_STR response_str = expect_response();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, response_str.status_E);
    TEST_ASSERT_FALSE(response_str.overridden_B);
    TEST_ASSERT_EQUAL_UINT32(200, response_str.raw_U32);    // what the program wrote in the meantime

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 300, 3));
    TEST_ASSERT_EQUAL_UINT16(300, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 3));
}

static void test_release_of_a_variable_that_is_not_overridden_is_harmless()
{
    start();
    send_command(DMAS_TU16, DMAS_MODE_RELEASE_OVERRIDE, RTDB_CANM_X_RXACTDIMMVAL, 0, 0);
    tTEST_RESPONSE_STR response_str = expect_response();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, response_str.status_E);
    TEST_ASSERT_FALSE(response_str.overridden_B);
}

static void test_override_with_a_bad_value_is_refused_and_changes_nothing()
{
    start();
    send_command(DMAS_TU16, DMAS_MODE_OVERRIDE, RTDB_CANM_X_RXACTDIMMVAL, 0, 5000);
    tTEST_RESPONSE_STR response_str = expect_response();
    TEST_ASSERT_EQUAL(DMAS_STATUS_VALUE_OUT_OF_RANGE, response_str.status_E);
    TEST_ASSERT_FALSE(response_str.overridden_B);

    send_command(DMAS_TU16, DMAS_MODE_WRITE, RTDB_CANM_X_RXACTDIMMVAL, 0, 5);
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, expect_response().status_E);   // the variable is not overridden
}

static void test_write_by_dmas_to_an_overridden_variable_is_kept_for_the_release()
{
    start();
    send_command(DMAS_TU16, DMAS_MODE_OVERRIDE, RTDB_CANM_X_RXACTDIMMVAL, 0, 600);
    expect_response();

    send_command(DMAS_TU16, DMAS_MODE_WRITE, RTDB_CANM_X_RXACTDIMMVAL, 0, 123);
    tTEST_RESPONSE_STR response_str = expect_response();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, response_str.status_E);
    TEST_ASSERT_TRUE(response_str.overridden_B);
    TEST_ASSERT_EQUAL_UINT32(600, response_str.raw_U32);

    send_command(DMAS_TU16, DMAS_MODE_RELEASE_OVERRIDE, RTDB_CANM_X_RXACTDIMMVAL, 0, 0);
    TEST_ASSERT_EQUAL_UINT32(123, expect_response().raw_U32);
    TEST_ASSERT_EQUAL_UINT32(0, rtdp_getBlockedWriteCount());   // only the program's blocked writes are counted
}

static void test_override_ends_after_the_timeout_unless_it_is_repeated()
{
    start();
    send_command(DMAS_TU16, DMAS_MODE_OVERRIDE, RTDB_CANM_X_RXACTDIMMVAL, 0, 600);
    expect_response();

    test_rtdp_advanceTime(RTDP_TI_MS_OVERRIDE_TIMEOUT_U32 - 1000);
    send_command(DMAS_TU16, DMAS_MODE_OVERRIDE, RTDB_CANM_X_RXACTDIMMVAL, 0, 601);      // repeated command
    expect_response();
    test_rtdp_advanceTime(RTDP_TI_MS_OVERRIDE_TIMEOUT_U32 - 1000);
    rtdp_run_5ms();
    send_command(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 0, DMAS_STREAM_100ms);
    tTEST_RESPONSE_STR response_str = expect_response();
    TEST_ASSERT_TRUE(response_str.overridden_B);
    TEST_ASSERT_EQUAL_UINT32(601, response_str.raw_U32);

    test_rtdp_advanceTime(1000);   // lost link: nothing repeats the command
    rtdp_run_5ms();
    send_command(DMAS_TU16, DMAS_MODE_READ_REQ, RTDB_CANM_X_RXACTDIMMVAL, 0, DMAS_STREAM_100ms);
    response_str = expect_response();
    TEST_ASSERT_FALSE(response_str.overridden_B);
    TEST_ASSERT_EQUAL_UINT32(0, response_str.raw_U32);
}

// Malformed requests

static void test_commands_with_invalid_mode_type_or_interval_are_dropped_and_reported()
{
    start();
    tU8 data_aU8[8] = {};
    tU32 canId_U32 = 0;

    data_aU8[0] = DMAS_NUM_OF_MODES;
    canId_U32 = DMAS_CAN_ID_CMD_BASE;
    dmas_canMsgParse_ev(data_aU8, &canId_U32);
    expect_error_report(0, ERRH_ERROR_LOW, DMAS_API_CAN_PARSE_U32, ERRID_DMAS_CAN_PARSE_MODE_OUT_OF_BOUNDS);

    data_aU8[0] = DMAS_MODE_WRITE;
    canId_U32 = DMAS_CAN_ID_CMD_BASE + DMAS_NUM_OF_TYPES;
    dmas_canMsgParse_ev(data_aU8, &canId_U32);
    expect_error_report(1, ERRH_ERROR_LOW, DMAS_API_CAN_PARSE_U32, ERRID_DMAS_CAN_PARSE_VAR_TYPE_OUT_OF_BOUNDS);

    canId_U32 = DMAS_CAN_ID_CMD_BASE - 1;       // below the first command ID
    dmas_canMsgParse_ev(data_aU8, &canId_U32);
    expect_error_report(2, ERRH_ERROR_LOW, DMAS_API_CAN_PARSE_U32, ERRID_DMAS_CAN_PARSE_VAR_TYPE_OUT_OF_BOUNDS);

    data_aU8[0] = DMAS_MODE_READ_REQ | (DMAS_NUM_OF_STREAMABLE_TIMES << DMAS_CMD_INTERVAL_SHIFT_U8);
    canId_U32 = DMAS_CAN_ID_CMD_BASE;
    dmas_canMsgParse_ev(data_aU8, &canId_U32);
    expect_error_report(3, ERRH_ERROR_LOW, DMAS_API_CAN_PARSE_U32, ERRID_DMAS_CAN_PARSE_TIME_INDEX);

    dmas_run_5ms();
    expect_no_response();
    TEST_ASSERT_EQUAL_UINT32(4, test_errh_getReportCount());
}

static void test_mode_and_interval_share_the_first_byte()
{
    start();
    // mode 0 (READ_REQ) with interval 5 (5000 ms) is 0x28, the reserved bits are ignored
    tU8 data_aU8[8] = {0x28 | 0xC0, RTDB_DIOM_X_INPUTSTATES, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF};
    tU32 canId_U32 = DMAS_CAN_ID_CMD_BASE + DMAS_TU32;
    dmas_canMsgParse_ev(data_aU8, &canId_U32);
    dmas_run_5ms();
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, expect_response().status_E);

    tDMAS_MESSAGEDATA_STR frame_str = {};
    for (tU32 i_U32 = 0; i_U32 < 998; i_U32++)      // the run that processed the command counted already, so 4995 ms are over now
    {
        dmas_run_5ms();
        TEST_ASSERT_FALSE(dmas_getReadyData().isReady_U8);
    }
    dmas_run_5ms();
    frame_str = dmas_getReadyData();
    TEST_ASSERT_TRUE(frame_str.isReady_U8);

    // WRITE uses bits 3-5 of the first byte for nothing, a value in the last bytes is no interval
    send_command(DMAS_TU32, DMAS_MODE_WRITE, RTDB_DIOM_X_INPUTSTATES, 0, 0x000000FF);
    TEST_ASSERT_EQUAL(DMAS_STATUS_OK, expect_response().status_E);
    TEST_ASSERT_EQUAL_UINT32(0xFF, rtdp_read<uint32_t>(RTDB_DIOM_X_INPUTSTATES));
}

static void test_commands_before_init_are_refused()
{
    dmas_deinit();
    tU8 data_aU8[8] = {};
    tU32 canId_U32 = DMAS_CAN_ID_CMD_BASE;
    dmas_canMsgParse_ev(data_aU8, &canId_U32);
    dmas_run_5ms();

    expect_error_report(0, ERRH_ERROR_CRITICAL, DMAS_API_CAN_PARSE_U32, ERRID_DMAS_CAN_PARSE_ERRH_MODULE_NOT_INIT);
    expect_no_response();
}

static void test_init_twice_and_without_configuration_are_reported()
{
    start();
    tDMAS_INITDATA_STR cfg_str = {};
    dmas_init(&cfg_str);
    expect_error_report(0, ERRH_NOTIF, DMAS_API_INIT_U32, ERRID_DMAS_INIT_ERRH_MODULE_ALREADY_INIT);

    dmas_deinit();
    dmas_init(nullptr);
    expect_error_report(1, ERRH_ERROR_CRITICAL, DMAS_API_INIT_U32, ERRID_DMAS_INIT_ERRH_POINTER_IS_NULL);
}

static void test_a_command_that_is_not_processed_yet_is_replaced_by_the_next_one()
{
    start();
    tU8 first_aU8[8] = {DMAS_MODE_WRITE, RTDB_DIOM_X_INPUTSTATES, 0, 0, 1, 0, 0, 0};
    tU8 second_aU8[8] = {DMAS_MODE_WRITE, RTDB_DIOM_X_INPUTSTATES, 0, 0, 2, 0, 0, 0};
    tU32 canId_U32 = DMAS_CAN_ID_CMD_BASE + DMAS_TU32;

    dmas_canMsgParse_ev(first_aU8, &canId_U32);
    dmas_canMsgParse_ev(second_aU8, &canId_U32);
    expect_error_report(0, ERRH_WARNING, DMAS_API_CAN_PARSE_U32, ERRID_DMAS_CAN_PARSE_DATA_OVERWRITE);

    dmas_run_5ms();
    TEST_ASSERT_EQUAL_UINT32(2, rtdp_read<uint32_t>(RTDB_DIOM_X_INPUTSTATES));
}

static void test_dmas_does_not_flood_the_error_buffer_with_bad_requests()
{
    start();

    // addresses that DMAS rejects itself do not reach RTDB at all
    for (tU32 i_U32 = 0; i_U32 < 100; i_U32++)
    {
        send_command(DMAS_TU8, DMAS_MODE_WRITE, RTDB_SIZE + (i_U32 % 100), i_U32, 1);
        send_command(DMAS_TU8, DMAS_MODE_WRITE, RTDB_MBCM_X_ACTUALRELAYSTATES, 16 + i_U32, 1);
        send_command(DMAS_TU16, DMAS_MODE_WRITE, RTDB_MBCM_X_ACTUALRELAYSTATES, 0, 1);
        dmas_getReadyData();
        dmas_getReadyData();
        dmas_getReadyData();
    }
    TEST_ASSERT_EQUAL_UINT32(0, test_errh_getReportCount());

    // values outside the limits are refused by RTDB, which reports only a few of them per window
    for (tU32 i_U32 = 0; i_U32 < 100; i_U32++)
    {
        send_command(DMAS_TU16, DMAS_MODE_WRITE, RTDB_CANM_X_RXACTDIMMVAL, i_U32 % 32, 5000);
        TEST_ASSERT_EQUAL(DMAS_STATUS_VALUE_OUT_OF_RANGE, expect_response().status_E);   // every request is still answered
    }
    TEST_ASSERT_EQUAL_UINT32(RTDP_NR_EXTERNAL_ERR_PER_WINDOW_U32, test_errh_getReportCount());
    TEST_ASSERT_EQUAL_UINT32(100 - RTDP_NR_EXTERNAL_ERR_PER_WINDOW_U32, rtdp_getSuppressedErrorCount());
}

int main(int argc, char** argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_response_frame_layout);
    RUN_TEST(test_value_of_every_type_is_encoded_in_the_response);
    RUN_TEST(test_write_of_every_type);
    RUN_TEST(test_bytes_above_the_size_of_the_type_are_ignored);
    RUN_TEST(test_write_response_carries_the_value_that_was_written);
    RUN_TEST(test_value_outside_the_limits_is_refused_and_not_written);
    RUN_TEST(test_invalid_address_is_answered_with_a_status);
    RUN_TEST(test_all_modes_check_the_address);
    RUN_TEST(test_unavailable_corrupted_and_busy_variables_are_reported);
    RUN_TEST(test_database_that_is_not_initialized_is_unavailable);
    RUN_TEST(test_quality_is_reported);
    RUN_TEST(test_override_sets_the_value_and_flags_the_response);
    RUN_TEST(test_release_gives_the_variable_back_to_the_program);
    RUN_TEST(test_release_of_a_variable_that_is_not_overridden_is_harmless);
    RUN_TEST(test_override_with_a_bad_value_is_refused_and_changes_nothing);
    RUN_TEST(test_write_by_dmas_to_an_overridden_variable_is_kept_for_the_release);
    RUN_TEST(test_override_ends_after_the_timeout_unless_it_is_repeated);
    RUN_TEST(test_commands_with_invalid_mode_type_or_interval_are_dropped_and_reported);
    RUN_TEST(test_mode_and_interval_share_the_first_byte);
    RUN_TEST(test_commands_before_init_are_refused);
    RUN_TEST(test_init_twice_and_without_configuration_are_reported);
    RUN_TEST(test_a_command_that_is_not_processed_yet_is_replaced_by_the_next_one);
    RUN_TEST(test_dmas_does_not_flood_the_error_buffer_with_bad_requests);
    UNITY_END();
    return 0;
}
