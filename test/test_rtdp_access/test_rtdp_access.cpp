// RTDB platform module: access functions, error mapping, mutex use, CRC callback and initialization order

#include "test_helper.h"
#include <unity.h>
#include "mdll.h"

using namespace rtdb;

static void expect_report(tU32 Index_U32, tERRH_ERRORTYPE_E Level_E, tU32 ApiId_U32, tU32 ErrorId_U32)
{
    if (ApiId_U32 >= RTDP_API_RTDB_UNKNOWN_U32)
    {
        ErrorId_U32 = ERRID_RTDB_LIBRARY_BASE +
            (ApiId_U32 - RTDP_API_RTDB_UNKNOWN_U32) * RTDP_DIAG_ERROR_STRIDE_U32 + ErrorId_U32;
    }
    tTEST_ERRHREPORT_STR report_str = test_errh_getReport(Index_U32);
    UNITY_TEST_ASSERT_EQUAL_UINT32(Level_E, report_str.level_E, __LINE__, "Wrong error level");
    UNITY_TEST_ASSERT_EQUAL_UINT32(MODULE_RTDB, report_str.moduleId_U32, __LINE__, "Wrong module");
    UNITY_TEST_ASSERT_EQUAL_UINT32(0, report_str.instanceId_U32, __LINE__, "Wrong instance");
    UNITY_TEST_ASSERT_EQUAL_UINT32(ApiId_U32, report_str.apiId_U32, __LINE__, "Wrong API ID");
    UNITY_TEST_ASSERT_EQUAL_UINT32(ErrorId_U32, report_str.errorId_U32, __LINE__, "Wrong error ID");
}

// Values

static void test_scalar_values_round_trip()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 0xDEADBEEF));
    TEST_ASSERT_EQUAL_UINT32(0xDEADBEEF, rtdp_read<uint32_t>(RTDB_DIOM_X_INPUTSTATES));

    uint32_t value = 0;
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_readChecked<uint32_t>(RTDB_DIOM_X_INPUTSTATES, value));
    TEST_ASSERT_EQUAL_UINT32(0xDEADBEEF, value);
    TEST_ASSERT_EQUAL_UINT32(0, test_errh_getReportCount());
}

static void test_array_elements_round_trip_independently()
{
    for (tU32 i_U32 = 0; i_U32 < RTDB_CANM_X_RXACTDIMMVAL_SIZE; i_U32++)
    {
        TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 10 + i_U32, i_U32));
    }
    for (tU32 i_U32 = 0; i_U32 < RTDB_CANM_X_RXACTDIMMVAL_SIZE; i_U32++)
    {
        TEST_ASSERT_EQUAL_UINT16(10 + i_U32, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, i_U32));
    }
}

static void test_float_and_bool_values_round_trip()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<float>(RTDB_MBCM_X_SDM120MREADINGS_5, 230.5f, 3));
    TEST_ASSERT_EQUAL_FLOAT(230.5f, rtdp_read<float>(RTDB_MBCM_X_SDM120MREADINGS_5, 3));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, rtdp_read<float>(RTDB_MBCM_X_SDM120MREADINGS_5, 4));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<bool>(RTDB_CANM_S_TXGPIOSTATES, true, 31));
    TEST_ASSERT_TRUE(rtdp_read<bool>(RTDB_CANM_S_TXGPIOSTATES, 31));
    TEST_ASSERT_FALSE(rtdp_read<bool>(RTDB_CANM_S_TXGPIOSTATES, 30));
}

static void test_tb_boolean_arrays_remain_distinct_from_bytes()
{
    const tB written_aB[] = {true, false, true};
    tB read_aB[3] = {};
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_writeArray<tB>(RTDB_CANM_S_TXGPIOSTATES, written_aB, 3));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_readArray<tB>(RTDB_CANM_S_TXGPIOSTATES, read_aB, 3));
    TEST_ASSERT_TRUE(read_aB[0]);
    TEST_ASSERT_FALSE(read_aB[1]);
    TEST_ASSERT_TRUE(read_aB[2]);

    tU8 byte_U8 = 0;
    TEST_ASSERT_EQUAL(RTDB_ERR_TYPE_MISMATCH, rtdp_readChecked<tU8>(RTDB_CANM_S_TXGPIOSTATES, byte_U8));
}

static void test_array_operations_work_on_ranges()
{
    const uint8_t written[4] = {1, 2, 3, 4};
    uint8_t read[16] = {};

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_writeArray<uint8_t>(RTDB_MBCM_X_ACTUALRELAYSTATES, written, 4, 6));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_readArray<uint8_t>(RTDB_MBCM_X_ACTUALRELAYSTATES, read, 16));
    TEST_ASSERT_EQUAL_UINT8(0, read[5]);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(written, &read[6], 4);
    TEST_ASSERT_EQUAL_UINT8(0, read[10]);
}

static void test_read_of_unreadable_value_returns_zero()
{
    TEST_ASSERT_EQUAL_UINT32(0, rtdp_read<uint32_t>(RTDB_SIZE));
    TEST_ASSERT_EQUAL_UINT32(0, rtdp_read<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 1));
}

// Quality

static void test_write_makes_a_variable_good_and_quality_can_be_set()
{
    TEST_ASSERT_EQUAL(RTDB_QUALITY_UNRELIABLE, rtdp_getQuality(RTDB_DIOM_X_INPUTSTATES));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 1));
    TEST_ASSERT_EQUAL(RTDB_QUALITY_GOOD, rtdp_getQuality(RTDB_DIOM_X_INPUTSTATES));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_setQuality(RTDB_DIOM_X_INPUTSTATES, RTDB_QUALITY_BAD));
    TEST_ASSERT_EQUAL(RTDB_QUALITY_BAD, rtdp_getQuality(RTDB_DIOM_X_INPUTSTATES));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 2, 0, RTDB_QUALITY_UNRELIABLE));
    TEST_ASSERT_EQUAL(RTDB_QUALITY_UNRELIABLE, rtdp_getQuality(RTDB_DIOM_X_INPUTSTATES));
}

static void test_quality_of_an_unknown_variable_is_bad()
{
    TEST_ASSERT_EQUAL(RTDB_QUALITY_BAD, rtdp_getQuality(RTDB_SIZE));
}

// Error mapping

static void test_value_out_of_range_is_a_warning()
{
    TEST_ASSERT_EQUAL(RTDB_ERR_VALUE_OUT_OF_RANGE, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 1001, 0));

    TEST_ASSERT_EQUAL_UINT32(1, test_errh_getReportCount());
    expect_report(0, ERRH_WARNING, RTDP_API_RTDB_SETVAR_U32, RTDB_ERR_VALUE_OUT_OF_RANGE);
    TEST_ASSERT_EQUAL_UINT16(0, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));
}

static void test_invalid_id_index_and_type_are_low_errors()
{
    uint32_t value = 0;
    uint16_t narrowValue = 0;

    TEST_ASSERT_EQUAL(RTDB_ERR_INVALID_ID, rtdp_readChecked<uint32_t>(RTDB_SIZE, value));
    expect_report(0, ERRH_ERROR_LOW, RTDP_API_RTDB_GETVAR_U32, RTDB_ERR_INVALID_ID);

    TEST_ASSERT_EQUAL(RTDB_ERR_INDEX_OUT_OF_RANGE, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 1, 1));
    expect_report(1, ERRH_ERROR_LOW, RTDP_API_RTDB_SETVAR_U32, RTDB_ERR_INDEX_OUT_OF_RANGE);

    TEST_ASSERT_EQUAL(RTDB_ERR_TYPE_MISMATCH, rtdp_readChecked<uint16_t>(RTDB_DIOM_X_INPUTSTATES, narrowValue));
    expect_report(2, ERRH_ERROR_LOW, RTDP_API_RTDB_GETVAR_U32, RTDB_ERR_TYPE_MISMATCH);

    uint8_t array[17] = {};
    TEST_ASSERT_EQUAL(RTDB_ERR_INDEX_OUT_OF_RANGE, rtdp_readArray<uint8_t>(RTDB_MBCM_X_ACTUALRELAYSTATES, array, 17));
    expect_report(3, ERRH_ERROR_LOW, RTDP_API_RTDB_GETVARARRAY_U32, RTDB_ERR_INDEX_OUT_OF_RANGE);

    TEST_ASSERT_EQUAL(RTDB_ERR_INDEX_OUT_OF_RANGE, rtdp_writeArray<uint8_t>(RTDB_MBCM_X_ACTUALRELAYSTATES, array, 17));
    expect_report(4, ERRH_ERROR_LOW, RTDP_API_RTDB_SETVARARRAY_U32, RTDB_ERR_INDEX_OUT_OF_RANGE);

    TEST_ASSERT_EQUAL_UINT32(5, test_errh_getReportCount());
}

static void test_allocation_failure_is_critical_and_crc_mismatch_is_high()
{
    rtdb::report_error(RTDB_ERR_ALLOCATION_FAILED, "rtdb::configVar: Allocation failed");
    expect_report(0, ERRH_ERROR_CRITICAL, RTDP_API_RTDB_CONFIGVAR_U32, RTDB_ERR_ALLOCATION_FAILED);

    rtdb::report_error(RTDB_ERR_CRC_MISMATCH, "rtdb::getVar: CRC mismatch");
    expect_report(1, ERRH_ERROR_HIGH, RTDP_API_RTDB_GETVAR_U32, RTDB_ERR_CRC_MISMATCH);
}

static void test_every_rtdb_operation_has_its_own_api_id()
{
    rtdb_var_t metadata = {};
    uint8_t array[2] = {};
    uint8_t value = 0;

    rtdb::configVar<uint8_t>(RTDB_SIZE, 0, 0, 1);
    rtdb::setVar<uint8_t>(RTDB_SIZE, 0);
    rtdb::getVar<uint8_t>(RTDB_SIZE, value);
    rtdb::setVarArray<uint8_t>(RTDB_SIZE, array, 2);
    rtdb::getVarArray<uint8_t>(RTDB_SIZE, array, 2);
    rtdb::setVarControl(RTDB_SIZE, RTDB_CONTROL_NORMAL);
    rtdb::removeVar(RTDB_SIZE);
    rtdb::setVarQuality(RTDB_SIZE, RTDB_QUALITY_GOOD);
    rtdb::setVarLimits<uint8_t>(RTDB_SIZE, 0, 1);
    rtdb::setVarUnit(RTDB_SIZE, "");
    rtdb::setVarComment(RTDB_SIZE, "");
    rtdb::getVarMetadata(RTDB_SIZE, metadata);
    rtdb::quarantineVar(RTDB_SIZE);

    const tU32 expectedApi_aU32[] =
    {
        RTDP_API_RTDB_CONFIGVAR_U32, RTDP_API_RTDB_SETVAR_U32, RTDP_API_RTDB_GETVAR_U32, RTDP_API_RTDB_SETVARARRAY_U32,
        RTDP_API_RTDB_GETVARARRAY_U32, RTDP_API_RTDB_SETVARCONTROL_U32, RTDP_API_RTDB_REMOVEVAR_U32, RTDP_API_RTDB_SETVARQUALITY_U32,
        RTDP_API_RTDB_SETVARLIMITS_U32, RTDP_API_RTDB_SETVARUNIT_U32, RTDP_API_RTDB_SETVARCOMMENT_U32, RTDP_API_RTDB_GETVARMETADATA_U32,
        RTDP_API_RTDB_QUARANTINEVAR_U32,
    };
    const tU32 nr_expected_U32 = sizeof(expectedApi_aU32) / sizeof(expectedApi_aU32[0]);

    TEST_ASSERT_EQUAL_UINT32(nr_expected_U32, test_errh_getReportCount());
    for (tU32 i_U32 = 0; i_U32 < nr_expected_U32; i_U32++)
    {
        expect_report(i_U32, ERRH_ERROR_LOW, expectedApi_aU32[i_U32], RTDB_ERR_INVALID_ID);
    }
}

static void test_unknown_operation_gets_the_unknown_api_id()
{
    rtdb::report_error(RTDB_ERR_INVALID_ID, "something else");
    rtdb::report_error(RTDB_ERR_INVALID_ID, nullptr);
    rtdb::report_error(RTDB_ERR_INVALID_ID, "rtdb::setVarSomethingNew: Invalid ID");

    TEST_ASSERT_EQUAL_UINT32(3, test_errh_getReportCount());
    expect_report(0, ERRH_ERROR_LOW, RTDP_API_RTDB_UNKNOWN_U32, RTDB_ERR_INVALID_ID);
    expect_report(1, ERRH_ERROR_LOW, RTDP_API_RTDB_UNKNOWN_U32, RTDB_ERR_INVALID_ID);
    expect_report(2, ERRH_ERROR_LOW, RTDP_API_RTDB_UNKNOWN_U32, RTDB_ERR_INVALID_ID);
}

// Corruption

static void test_corrupted_variable_is_reported_marked_bad_and_usable_again()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 5));
    static_cast<uint32_t*>(rtdb_vars[RTDB_DIOM_X_INPUTSTATES].data)[0] = 6;     // changed behind the CRC's back

    uint32_t value = 0;
    TEST_ASSERT_EQUAL(RTDB_ERR_CRC_MISMATCH, rtdp_readChecked<uint32_t>(RTDB_DIOM_X_INPUTSTATES, value));
    expect_report(0, ERRH_ERROR_HIGH, RTDP_API_RTDB_GETVAR_U32, RTDB_ERR_CRC_MISMATCH);
    TEST_ASSERT_EQUAL_UINT32(1, test_errh_getReportCount());

    // from now on the variable can be accessed, but nobody should trust it
    TEST_ASSERT_EQUAL(RTDB_QUALITY_BAD, rtdp_getQuality(RTDB_DIOM_X_INPUTSTATES));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_readChecked<uint32_t>(RTDB_DIOM_X_INPUTSTATES, value));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 7));
    TEST_ASSERT_EQUAL(RTDB_QUALITY_GOOD, rtdp_getQuality(RTDB_DIOM_X_INPUTSTATES));
    TEST_ASSERT_EQUAL_UINT32(1, test_errh_getReportCount());
}

// Mutex and CRC

static void test_every_operation_takes_the_mutex_once()
{
    uint8_t array[4] = {};
    rtdb_var_t metadata = {};
    tU32 locks_U32 = test_rtdp_getLockCount();

    rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 1);
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 1, test_rtdp_getLockCount());
    rtdp_read<uint32_t>(RTDB_DIOM_X_INPUTSTATES);
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 2, test_rtdp_getLockCount());
    rtdp_writeArray<uint8_t>(RTDB_MBCM_X_ACTUALRELAYSTATES, array, 4);
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 3, test_rtdp_getLockCount());
    rtdp_readArray<uint8_t>(RTDB_MBCM_X_ACTUALRELAYSTATES, array, 4);
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 4, test_rtdp_getLockCount());
    rtdp_getMetadata(RTDB_DIOM_X_INPUTSTATES, metadata);
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 5, test_rtdp_getLockCount());
    rtdp_setQuality(RTDB_DIOM_X_INPUTSTATES, RTDB_QUALITY_BAD);
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 6, test_rtdp_getLockCount());
    rtdp_getQuality(RTDB_DIOM_X_INPUTSTATES);
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 7, test_rtdp_getLockCount());
    rtdp_override<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 1);
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 8, test_rtdp_getLockCount());
    rtdp_releaseOverride(RTDB_DIOM_X_INPUTSTATES);
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 9, test_rtdp_getLockCount());
    rtdp_setLimits<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 0, 10);
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 10, test_rtdp_getLockCount());
    rtdp_setUnit(RTDB_DIOM_X_INPUTSTATES, "V");
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 11, test_rtdp_getLockCount());
    rtdp_setComment(RTDB_DIOM_X_INPUTSTATES, "comment");
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 12, test_rtdp_getLockCount());

    TEST_ASSERT_EQUAL_UINT32(1, test_rtdp_getMaxLockDepth());
}

static void test_error_reporting_does_not_use_the_mutex()
{
    tU32 locks_U32 = test_rtdp_getLockCount();

    // errors reported by RTDB while the mutex is held
    rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 1001);
    TEST_ASSERT_EQUAL_UINT32(1, test_errh_getReportCount());
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 1, test_rtdp_getLockCount());

    // and by RTDB without any operation of this module
    rtdb::report_error(RTDB_ERR_INVALID_ID, "rtdb::getVar: Invalid ID");
    TEST_ASSERT_EQUAL_UINT32(locks_U32 + 1, test_rtdp_getLockCount());
    TEST_ASSERT_EQUAL_UINT32(1, test_rtdp_getMaxLockDepth());
}

static void test_failure_to_take_the_mutex_is_reported_and_nothing_is_accessed()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 3));
    test_rtdp_setLockFails(true);

    uint32_t value = 99;
    TEST_ASSERT_EQUAL(RTDP_ERR_LOCK_FAILED, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 4));
    TEST_ASSERT_EQUAL(RTDP_ERR_LOCK_FAILED, rtdp_readChecked<uint32_t>(RTDB_DIOM_X_INPUTSTATES, value));
    TEST_ASSERT_EQUAL_UINT32(99, value);
    TEST_ASSERT_EQUAL_UINT32(0, rtdp_read<uint32_t>(RTDB_DIOM_X_INPUTSTATES));
    TEST_ASSERT_EQUAL(RTDP_ERR_LOCK_FAILED, rtdp_releaseOverride(RTDB_DIOM_X_INPUTSTATES));

    TEST_ASSERT_EQUAL_UINT32(4, test_errh_getReportCount());
    expect_report(0, ERRH_WARNING, RTDP_API_LOCK_U32, ERRID_RTDB_LOCK_LOCK_FAILED);

    test_rtdp_setLockFails(false);
    TEST_ASSERT_EQUAL_UINT32(3, rtdp_read<uint32_t>(RTDB_DIOM_X_INPUTSTATES));
}

static void test_crc_callback_is_used_for_every_operation()
{
    tU32 calls_U32 = test_rtdp_getCrcCallCount();
    rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 1);
    tU32 callsAfterWrite_U32 = test_rtdp_getCrcCallCount();
    TEST_ASSERT_TRUE(callsAfterWrite_U32 > calls_U32);

    rtdp_read<uint32_t>(RTDB_DIOM_X_INPUTSTATES);
    TEST_ASSERT_TRUE(test_rtdp_getCrcCallCount() > callsAfterWrite_U32);
}

static void test_crc_chains_over_metadata_data_and_shadow()
{
    // The callback gets the result of the previous call as its first argument, which the hardware CRC continues from
    tU32 calls_U32 = test_rtdp_getCrcCallCount();
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 1));
    // a check and an update, each CRCs the metadata, the data and the shadow data in turn
    TEST_ASSERT_EQUAL_UINT32(calls_U32 + 2 * 3, test_rtdp_getCrcCallCount());
}

// Initialization order

static void test_nothing_can_be_accessed_before_init()
{
    test_rtdp_deinit();
    uint32_t value = 0;

    TEST_ASSERT_FALSE(rtdp_isInit());
    TEST_ASSERT_EQUAL(RTDB_ERR_MODULE_UNINITIALIZED, rtdp_readChecked<uint32_t>(RTDB_DIOM_X_INPUTSTATES, value));
    TEST_ASSERT_EQUAL(RTDB_ERR_MODULE_UNINITIALIZED, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 1));
    TEST_ASSERT_EQUAL_UINT32(0, test_rtdp_getLockCount());

    expect_report(0, ERRH_ERROR_CRITICAL, RTDP_API_LOCK_U32, ERRID_RTDB_LOCK_ERRH_MODULE_NOT_INIT);
}

static void test_init_twice_is_reported_and_keeps_the_database()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 8));
    test_rtdp_init();

    expect_report(0, ERRH_NOTIF, RTDP_API_INIT_U32, ERRID_RTDB_INIT_ERRH_MODULE_ALREADY_INIT);
    TEST_ASSERT_EQUAL_UINT32(8, rtdp_read<uint32_t>(RTDB_DIOM_X_INPUTSTATES));
}

static void test_init_with_missing_callbacks_is_refused()
{
    test_rtdp_deinit();

    rtdp_init(nullptr);
    expect_report(0, ERRH_ERROR_CRITICAL, RTDP_API_INIT_U32, ERRID_RTDB_INIT_ERRH_POINTER_IS_NULL);
    TEST_ASSERT_FALSE(rtdp_isInit());

    tRTDP_INITDATA_STR incomplete_str = {};
    rtdp_init(&incomplete_str);
    expect_report(1, ERRH_ERROR_CRITICAL, RTDP_API_INIT_U32, ERRID_RTDB_INIT_ERRH_POINTER_IS_NULL);
    TEST_ASSERT_FALSE(rtdp_isInit());
}

static void test_init_configures_every_variable_before_it_can_be_read()
{
    test_rtdp_deinit();
    test_rtdp_init();

    for (tU32 id_U32 = 0; id_U32 < RTDB_SIZE; id_U32++)
    {
        TEST_ASSERT_NOT_NULL(rtdb_vars[id_U32].data);
    }
    TEST_ASSERT_EQUAL_UINT32(500, rtdp_read<uint32_t>(RTDB_DIOM_TI_US_TASKTIME));
}

// Rate limit of errors that external access causes

static void test_errors_of_external_access_are_rate_limited()
{
    uint32_t value = 0;
    for (tU32 i_U32 = 0; i_U32 < 20; i_U32++)
    {
        TEST_ASSERT_EQUAL(RTDB_ERR_INVALID_ID, rtdp_readChecked<uint32_t>(RTDB_SIZE, value, 0, RTDP_ORIGIN_EXTERNAL));
    }

    TEST_ASSERT_EQUAL_UINT32(RTDP_NR_EXTERNAL_ERR_PER_WINDOW_U32, test_errh_getReportCount());
    TEST_ASSERT_EQUAL_UINT32(20 - RTDP_NR_EXTERNAL_ERR_PER_WINDOW_U32, rtdp_getSuppressedErrorCount());

    // a new window allows reports again
    test_rtdp_advanceTime(RTDP_TI_MS_EXTERNAL_ERR_WINDOW_U32);
    rtdp_readChecked<uint32_t>(RTDB_SIZE, value, 0, RTDP_ORIGIN_EXTERNAL);
    TEST_ASSERT_EQUAL_UINT32(RTDP_NR_EXTERNAL_ERR_PER_WINDOW_U32 + 1, test_errh_getReportCount());
}

static void test_errors_of_the_program_are_not_rate_limited()
{
    uint32_t value = 0;
    for (tU32 i_U32 = 0; i_U32 < 20; i_U32++)
    {
        rtdp_readChecked<uint32_t>(RTDB_SIZE, value);
    }
    TEST_ASSERT_EQUAL_UINT32(20, test_errh_getReportCount());
    TEST_ASSERT_EQUAL_UINT32(0, rtdp_getSuppressedErrorCount());
}

static void test_corruption_found_by_external_access_is_always_reported()
{
    uint32_t value = 0;
    for (tU32 i_U32 = 0; i_U32 < 20; i_U32++)
    {
        rtdp_readChecked<uint32_t>(RTDB_SIZE, value, 0, RTDP_ORIGIN_EXTERNAL);  // uses up the reports of the window
    }
    tU32 reports_U32 = test_errh_getReportCount();

    static_cast<uint32_t*>(rtdb_vars[RTDB_DIOM_X_INPUTSTATES].data)[0] = 6;
    TEST_ASSERT_EQUAL(RTDB_ERR_CRC_MISMATCH, rtdp_readChecked<uint32_t>(RTDB_DIOM_X_INPUTSTATES, value, 0, RTDP_ORIGIN_EXTERNAL));
    TEST_ASSERT_EQUAL_UINT32(reports_U32 + 1, test_errh_getReportCount());
    expect_report(reports_U32, ERRH_ERROR_HIGH, RTDP_API_RTDB_GETVAR_U32, RTDB_ERR_CRC_MISMATCH);
}

int main(int argc, char** argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_scalar_values_round_trip);
    RUN_TEST(test_array_elements_round_trip_independently);
    RUN_TEST(test_float_and_bool_values_round_trip);
    RUN_TEST(test_tb_boolean_arrays_remain_distinct_from_bytes);
    RUN_TEST(test_array_operations_work_on_ranges);
    RUN_TEST(test_read_of_unreadable_value_returns_zero);
    RUN_TEST(test_write_makes_a_variable_good_and_quality_can_be_set);
    RUN_TEST(test_quality_of_an_unknown_variable_is_bad);
    RUN_TEST(test_value_out_of_range_is_a_warning);
    RUN_TEST(test_invalid_id_index_and_type_are_low_errors);
    RUN_TEST(test_allocation_failure_is_critical_and_crc_mismatch_is_high);
    RUN_TEST(test_every_rtdb_operation_has_its_own_api_id);
    RUN_TEST(test_unknown_operation_gets_the_unknown_api_id);
    RUN_TEST(test_corrupted_variable_is_reported_marked_bad_and_usable_again);
    RUN_TEST(test_every_operation_takes_the_mutex_once);
    RUN_TEST(test_error_reporting_does_not_use_the_mutex);
    RUN_TEST(test_failure_to_take_the_mutex_is_reported_and_nothing_is_accessed);
    RUN_TEST(test_crc_callback_is_used_for_every_operation);
    RUN_TEST(test_crc_chains_over_metadata_data_and_shadow);
    RUN_TEST(test_nothing_can_be_accessed_before_init);
    RUN_TEST(test_init_twice_is_reported_and_keeps_the_database);
    RUN_TEST(test_init_with_missing_callbacks_is_refused);
    RUN_TEST(test_init_configures_every_variable_before_it_can_be_read);
    RUN_TEST(test_errors_of_external_access_are_rate_limited);
    RUN_TEST(test_errors_of_the_program_are_not_rate_limited);
    RUN_TEST(test_corruption_found_by_external_access_is_always_reported);
    UNITY_END();
    return 0;
}
