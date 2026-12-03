// RTDB platform module: override rules, shadow values, override timeout and runtime metadata changes

#include "test_helper.h"
#include <unity.h>
#include "mdll.h"

using namespace rtdb;

static void expect_report(tU32 Index_U32, tERRH_ERRORTYPE_E Level_E, tU32 InstanceId_U32, tU32 ApiId_U32, tU32 ErrorId_U32)
{
    tTEST_ERRHREPORT_STR report_str = test_errh_getReport(Index_U32);
    UNITY_TEST_ASSERT_EQUAL_UINT32(Level_E, report_str.level_E, __LINE__, "Wrong error level");
    UNITY_TEST_ASSERT_EQUAL_UINT32(MODULE_RTDB, report_str.moduleId_U32, __LINE__, "Wrong module");
    UNITY_TEST_ASSERT_EQUAL_UINT32(InstanceId_U32, report_str.instanceId_U32, __LINE__, "Wrong instance");
    UNITY_TEST_ASSERT_EQUAL_UINT32(ApiId_U32, report_str.apiId_U32, __LINE__, "Wrong API ID");
    UNITY_TEST_ASSERT_EQUAL_UINT32(ErrorId_U32, report_str.errorId_U32, __LINE__, "Wrong error ID");
}

static bool is_overridden(rtdb_id_t Id)
{
    rtdb_var_t metadata = {};
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_getMetadata(Id, metadata));
    return RTDB_CONTROL_OVERRIDE == metadata.controlType;
}

// Override

static void test_override_sets_the_value_and_the_program_cannot_change_it()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 100, 2));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 2));
    TEST_ASSERT_EQUAL_UINT16(500, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 2));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 200, 2));
    TEST_ASSERT_EQUAL_UINT16(500, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 2));
}

static void test_blocked_writes_are_successful_counted_and_noted()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 0));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 1, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 2, 1));
    const uint16_t values[3] = {1, 2, 3};
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_writeArray<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, values, 3));

    TEST_ASSERT_EQUAL_UINT32(3, rtdp_getBlockedWriteCount());
    TEST_ASSERT_EQUAL_UINT32(3, test_errh_getReportCount());
    expect_report(0, ERRH_NOTIF, RTDB_CANM_X_RXACTDIMMVAL, RTDP_API_WRITE_U32, ERRID_RTDB_WRITE_BLOCKED_WRITE);
}

static void test_writes_to_a_variable_that_is_not_overridden_are_not_counted()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 1, 0));
    TEST_ASSERT_EQUAL_UINT32(0, rtdp_getBlockedWriteCount());
    TEST_ASSERT_EQUAL_UINT32(0, test_errh_getReportCount());
}

static void test_release_restores_the_latest_write_of_the_program()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 100, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 200, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 300, 0));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_releaseOverride(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_FALSE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_EQUAL_UINT16(300, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));
}

static void test_release_without_writes_of_the_program_restores_the_value_from_before_the_override()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 100, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_releaseOverride(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_EQUAL_UINT16(100, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));
}

static void test_override_covers_the_whole_variable_but_only_changes_what_was_overridden()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 10, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 20, 1));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 1));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 11, 0));  // not applied, the variable is overridden
    TEST_ASSERT_EQUAL_UINT16(10, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));
    TEST_ASSERT_EQUAL_UINT16(500, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 1));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_releaseOverride(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_EQUAL_UINT16(11, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));
    TEST_ASSERT_EQUAL_UINT16(20, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 1));
}

static void test_other_variables_are_not_affected()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 7));
    TEST_ASSERT_EQUAL_UINT32(7, rtdp_read<uint32_t>(RTDB_DIOM_X_INPUTSTATES));
    TEST_ASSERT_EQUAL_UINT32(0, rtdp_getBlockedWriteCount());
}

static void test_override_quality_is_good_and_the_programs_quality_returns_on_release()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 100, 0, RTDB_QUALITY_BAD));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 0));
    TEST_ASSERT_EQUAL(RTDB_QUALITY_GOOD, rtdp_getQuality(RTDB_CANM_X_RXACTDIMMVAL));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 200, 0, RTDB_QUALITY_UNRELIABLE));
    TEST_ASSERT_EQUAL(RTDB_QUALITY_GOOD, rtdp_getQuality(RTDB_CANM_X_RXACTDIMMVAL));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_releaseOverride(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_EQUAL(RTDB_QUALITY_UNRELIABLE, rtdp_getQuality(RTDB_CANM_X_RXACTDIMMVAL));
}

static void test_failed_override_does_not_leave_the_variable_overridden()
{
    TEST_ASSERT_EQUAL(RTDB_ERR_VALUE_OUT_OF_RANGE, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 5000, 0));
    TEST_ASSERT_FALSE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));

    TEST_ASSERT_EQUAL(RTDB_ERR_INDEX_OUT_OF_RANGE, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 5, 32));
    TEST_ASSERT_FALSE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));

    TEST_ASSERT_EQUAL(RTDB_ERR_TYPE_MISMATCH, rtdp_override<uint32_t>(RTDB_CANM_X_RXACTDIMMVAL, 5, 0));
    TEST_ASSERT_FALSE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
}

static void test_failed_override_keeps_an_override_that_was_active()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 0));
    TEST_ASSERT_EQUAL(RTDB_ERR_VALUE_OUT_OF_RANGE, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 5000, 0));
    TEST_ASSERT_TRUE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_EQUAL_UINT16(500, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));
}

static void test_invalid_override_and_release_requests_are_refused()
{
    TEST_ASSERT_EQUAL(RTDB_ERR_INVALID_ID, rtdp_override<uint16_t>(RTDB_SIZE, 1, 0));
    TEST_ASSERT_EQUAL(RTDB_ERR_INVALID_ID, rtdp_releaseOverride(RTDB_SIZE));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_releaseOverride(RTDB_CANM_X_RXACTDIMMVAL));    // nothing to release is not an error
}

// Timeout

static void test_override_is_released_after_the_timeout()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 100, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 200, 0));

    test_rtdp_advanceTime(RTDP_TI_MS_OVERRIDE_TIMEOUT_U32 - 1);
    rtdp_run_5ms();
    TEST_ASSERT_TRUE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_EQUAL_UINT16(500, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));

    test_rtdp_advanceTime(1);
    rtdp_run_5ms();
    TEST_ASSERT_FALSE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_EQUAL_UINT16(200, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 300, 0));
    TEST_ASSERT_EQUAL_UINT16(300, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));
}

static void test_repeating_the_override_refreshes_the_timeout()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 0));
    for (tU32 i_U32 = 0; i_U32 < 5; i_U32++)
    {
        test_rtdp_advanceTime(RTDP_TI_MS_OVERRIDE_TIMEOUT_U32 - 500);
        TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500 + i_U32, 0));
        rtdp_run_5ms();
        TEST_ASSERT_TRUE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
    }

    // the link is lost: no more override commands
    test_rtdp_advanceTime(RTDP_TI_MS_OVERRIDE_TIMEOUT_U32);
    rtdp_run_5ms();
    TEST_ASSERT_FALSE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
}

static void test_each_variable_has_its_own_timeout_that_is_reported()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 1));
    test_rtdp_advanceTime(RTDP_TI_MS_OVERRIDE_TIMEOUT_U32 / 2);
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 0));

    test_rtdp_advanceTime(RTDP_TI_MS_OVERRIDE_TIMEOUT_U32 / 2);
    rtdp_run_5ms();
    TEST_ASSERT_FALSE(is_overridden(RTDB_DIOM_X_INPUTSTATES));
    TEST_ASSERT_TRUE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_EQUAL_UINT32(1, test_errh_getReportCount());
    expect_report(0, ERRH_NOTIF, RTDB_DIOM_X_INPUTSTATES, RTDP_API_RUN_U32, ERRID_RTDB_RUN_OVERRIDE_TIMEOUT);

    test_rtdp_advanceTime(RTDP_TI_MS_OVERRIDE_TIMEOUT_U32 / 2);
    rtdp_run_5ms();
    TEST_ASSERT_FALSE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_EQUAL_UINT32(2, test_errh_getReportCount());
}

static void test_released_override_is_not_released_again()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_releaseOverride(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 600, 0));    // a new override gets a new timeout
    test_rtdp_advanceTime(RTDP_TI_MS_OVERRIDE_TIMEOUT_U32 - 1);
    rtdp_run_5ms();
    TEST_ASSERT_TRUE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_EQUAL_UINT32(0, test_errh_getReportCount());
}

static void test_timeout_works_when_the_time_wraps_around()
{
    test_rtdp_setTime(0xFFFFFFFFu - 1000);
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 0));

    test_rtdp_setTime(0xFFFFFFFFu - 1);
    rtdp_run_5ms();
    TEST_ASSERT_TRUE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));

    test_rtdp_setTime(RTDP_TI_MS_OVERRIDE_TIMEOUT_U32 - 1000 - 2);   // 5 s after the override, on the other side of the wrap
    rtdp_run_5ms();
    TEST_ASSERT_TRUE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
    test_rtdp_advanceTime(2);
    rtdp_run_5ms();
    TEST_ASSERT_FALSE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
}

static void test_run_does_nothing_without_the_mutex_and_works_again_with_it()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 500, 0));
    test_rtdp_advanceTime(RTDP_TI_MS_OVERRIDE_TIMEOUT_U32);

    test_rtdp_setLockFails(true);
    rtdp_run_5ms();
    test_rtdp_setLockFails(false);
    TEST_ASSERT_TRUE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));

    rtdp_run_5ms();
    TEST_ASSERT_FALSE(is_overridden(RTDB_CANM_X_RXACTDIMMVAL));
}

static void test_run_before_init_does_nothing()
{
    test_rtdp_deinit();
    rtdp_run_5ms();
    TEST_ASSERT_EQUAL_UINT32(0, test_errh_getReportCount());
    TEST_ASSERT_EQUAL_UINT32(0, test_rtdp_getLockCount());
}

// Runtime metadata changes

static void test_limits_change_clamps_values_and_is_enforced()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 900, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_setLimits<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 100, 800));
    TEST_ASSERT_EQUAL_UINT16(800, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));
    TEST_ASSERT_EQUAL_UINT16(100, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 1));      // was 0, below the new minimum

    TEST_ASSERT_EQUAL(RTDB_ERR_VALUE_OUT_OF_RANGE, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 801, 0));
    TEST_ASSERT_EQUAL(RTDB_ERR_VALUE_OUT_OF_RANGE, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 99, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 100, 0));
}

static void test_invalid_limits_are_refused()
{
    TEST_ASSERT_EQUAL(RTDB_ERR_LIMITS_INVALID, rtdp_setLimits<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 800, 100));
    TEST_ASSERT_EQUAL(RTDB_ERR_TYPE_MISMATCH, rtdp_setLimits<uint32_t>(RTDB_CANM_X_RXACTDIMMVAL, 100, 800));
    TEST_ASSERT_EQUAL(RTDB_ERR_INVALID_ID, rtdp_setLimits<uint16_t>(RTDB_SIZE, 100, 800));
}

static void test_unit_and_comment_can_be_changed()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_setUnit(RTDB_CANM_X_RXACTDIMMVAL, "%"));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_setComment(RTDB_CANM_X_RXACTDIMMVAL, "New comment"));

    rtdb_var_t metadata = {};
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_getMetadata(RTDB_CANM_X_RXACTDIMMVAL, metadata));
    TEST_ASSERT_EQUAL_STRING("%", metadata.unit);
    TEST_ASSERT_EQUAL_STRING("New comment", metadata.comment);

    TEST_ASSERT_EQUAL(RTDB_ERR_SIZE, rtdp_setUnit(RTDB_CANM_X_RXACTDIMMVAL, "a unit that is far too long"));
    TEST_ASSERT_EQUAL(RTDB_ERR_INVALID_ID, rtdp_setUnit(RTDB_SIZE, "%"));
    TEST_ASSERT_EQUAL(RTDB_ERR_INVALID_ID, rtdp_setComment(RTDB_SIZE, "c"));
}

static void test_metadata_changes_keep_the_crc_valid_and_work_during_an_override()
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 900, 0));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 950, 0));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_setLimits<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0, 700));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_setUnit(RTDB_CANM_X_RXACTDIMMVAL, "pm"));
    TEST_ASSERT_EQUAL_UINT16(700, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_releaseOverride(RTDB_CANM_X_RXACTDIMMVAL));
    TEST_ASSERT_EQUAL_UINT16(700, rtdp_read<uint16_t>(RTDB_CANM_X_RXACTDIMMVAL, 0));    // the blocked write of 950 was clamped as well
    TEST_ASSERT_EQUAL_UINT32(0, test_errh_getReportCount() - 1);                        // only the note about the blocked write
}

int main(int argc, char** argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_override_sets_the_value_and_the_program_cannot_change_it);
    RUN_TEST(test_blocked_writes_are_successful_counted_and_noted);
    RUN_TEST(test_writes_to_a_variable_that_is_not_overridden_are_not_counted);
    RUN_TEST(test_release_restores_the_latest_write_of_the_program);
    RUN_TEST(test_release_without_writes_of_the_program_restores_the_value_from_before_the_override);
    RUN_TEST(test_override_covers_the_whole_variable_but_only_changes_what_was_overridden);
    RUN_TEST(test_other_variables_are_not_affected);
    RUN_TEST(test_override_quality_is_good_and_the_programs_quality_returns_on_release);
    RUN_TEST(test_failed_override_does_not_leave_the_variable_overridden);
    RUN_TEST(test_failed_override_keeps_an_override_that_was_active);
    RUN_TEST(test_invalid_override_and_release_requests_are_refused);
    RUN_TEST(test_override_is_released_after_the_timeout);
    RUN_TEST(test_repeating_the_override_refreshes_the_timeout);
    RUN_TEST(test_each_variable_has_its_own_timeout_that_is_reported);
    RUN_TEST(test_released_override_is_not_released_again);
    RUN_TEST(test_timeout_works_when_the_time_wraps_around);
    RUN_TEST(test_run_does_nothing_without_the_mutex_and_works_again_with_it);
    RUN_TEST(test_run_before_init_does_nothing);
    RUN_TEST(test_limits_change_clamps_values_and_is_enforced);
    RUN_TEST(test_invalid_limits_are_refused);
    RUN_TEST(test_unit_and_comment_can_be_changed);
    RUN_TEST(test_metadata_changes_keep_the_crc_valid_and_work_during_an_override);
    UNITY_END();
    return 0;
}
