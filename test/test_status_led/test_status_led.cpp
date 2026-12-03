#include "test_helper.h"
#include "stled.h"

static void assertOutputs(tSTLED_OUTPUTS_STR Outputs_str, tB Green_tB, tB Yellow_tB, tB Red_tB)
{
    TEST_ASSERT_EQUAL(Green_tB, Outputs_str.green_tB);
    TEST_ASSERT_EQUAL(Yellow_tB, Outputs_str.yellow_tB);
    TEST_ASSERT_EQUAL(Red_tB, Outputs_str.red_tB);
}

static void test_status_patterns_and_priority(void)
{
    assertOutputs(stled_getOutputs(true, ERRH_NOTIF, 0), false, true, false);
    assertOutputs(stled_getOutputs(true, ERRH_WARNING, 500000), false, true, false);
    assertOutputs(stled_getOutputs(true, ERRH_ERROR_HIGH, 0), false, false, true);

    assertOutputs(stled_getOutputs(false, ERRH_NOTIF, 0), true, false, false);
    assertOutputs(stled_getOutputs(false, ERRH_NOTIF, 499999), true, false, false);
    assertOutputs(stled_getOutputs(false, ERRH_NOTIF, 500000), false, false, false);
    assertOutputs(stled_getOutputs(false, ERRH_NOTIF, 1000000), true, false, false);

    assertOutputs(stled_getOutputs(false, ERRH_WARNING, 0), false, true, false);
    assertOutputs(stled_getOutputs(false, ERRH_ERROR_LOW, 500000), false, false, false);
    assertOutputs(stled_getOutputs(false, ERRH_ERROR_LOW, 1000000), false, true, false);
    assertOutputs(stled_getOutputs(false, ERRH_ERROR_HIGH, 500000), false, false, true);
    assertOutputs(stled_getOutputs(false, ERRH_ERROR_CRITICAL, 1000000), false, false, true);
}

static int64_t readTime(void)
{
    return 0;
}

static tVARS_TIMEDATA_STR readGlobalTime(void)
{
    return {};
}

static void test_severity_latch_preserves_reporting_and_survives_full_history(void)
{
    TEST_ASSERT_EQUAL(ERRH_NOTIF, errh_readLatchedSeverity());
    errh_reportError(ERRH_NOTIF, 10, 11, 12, 13);
    TEST_ASSERT_EQUAL(ERRH_NOTIF, errh_readLatchedSeverity());
    TEST_ASSERT_EQUAL_UINT32(1, test_errh_getReportCount());
    tTEST_ERRHREPORT_STR report_str = test_errh_getReport(0);
    TEST_ASSERT_EQUAL_UINT32(10, report_str.moduleId_U32);
    TEST_ASSERT_EQUAL_UINT32(13, report_str.errorId_U32);

    errh_deinit();
    tERRH_INITDATA_STR config_str = {
        .ti_us_readSystemTimeCallback_S64 = readTime,
        .ti_readCurrentGlobalTimeCallback_S64 = readGlobalTime,
        .reportErrorCallback = ERRH_INTERNAL_CALLBACK,
    };
    errh_init(&config_str);
    for (uint32_t i_U32 = 0; i_U32 < ERRH_NR_ERROR_BUFFER_SIZE_U32; i_U32++)
    {
        errh_reportError(ERRH_NOTIF, 1, i_U32, 2, 3);
    }

    TEST_ASSERT_EQUAL_UINT32(ERRH_NR_ERROR_BUFFER_SIZE_U32, errh_readReportedErrorCount());
    TEST_ASSERT_EQUAL(ERRH_WARNING, errh_readError(ERRH_NR_ERROR_BUFFER_SIZE_U32 - 1).errorLvl);
    TEST_ASSERT_EQUAL(ERRH_WARNING, errh_readLatchedSeverity());

    errh_reportError(ERRH_ERROR_LOW, 1, 0, 2, 4);
    TEST_ASSERT_EQUAL(ERRH_ERROR_LOW, errh_readLatchedSeverity());
    errh_reportError(ERRH_ERROR_HIGH, 1, 0, 2, 4);
    TEST_ASSERT_EQUAL(ERRH_ERROR_HIGH, errh_readLatchedSeverity());
    errh_reportError(ERRH_WARNING, 1, 0, 2, 4);
    TEST_ASSERT_EQUAL(ERRH_ERROR_HIGH, errh_readLatchedSeverity());
    errh_reportError(ERRH_ERROR_CRITICAL, 1, 0, 2, 4);
    TEST_ASSERT_EQUAL(ERRH_ERROR_CRITICAL, errh_readLatchedSeverity());
    TEST_ASSERT_EQUAL_UINT32(ERRH_NR_ERROR_BUFFER_SIZE_U32, errh_readReportedErrorCount());

    errh_clearErrorCount();
    errh_reportError(ERRH_WARNING, 1, 0, 2, 5);
    TEST_ASSERT_EQUAL(ERRH_ERROR_CRITICAL, errh_readLatchedSeverity());
    TEST_ASSERT_EQUAL(ERRH_WARNING, errh_readError(0).errorLvl);
    errh_deinit();
    TEST_ASSERT_EQUAL(ERRH_ERROR_CRITICAL, errh_readLatchedSeverity());
}

int main(int argc, char **argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_status_patterns_and_priority);
    RUN_TEST(test_severity_latch_preserves_reporting_and_survives_full_history);
    return UNITY_END();
}
