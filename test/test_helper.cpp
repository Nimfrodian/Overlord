#include "test_helper.h"
#include <stdio.h>
#include <stdarg.h>

#define TEST_NR_MAX_REPORTS_U32 ((tU32) 256)

static tERRH_ERRORDATA_STR lastErrorCode;
static tTEST_ERRHREPORT_STR reports_astr[TEST_NR_MAX_REPORTS_U32];
static tU32 reportCount_U32 = 0;
tERRH_ERRORDATA_STR noErrorCode =
{
    .moduleId = 0,
    .instanceId = 0,
    .apiId = 0,
    .errorId = 0,
    .errorLvl = ERRH_ERRORTYPE_UNDEF,
    .ti_globalTime = {
        .year_U16 = 0,
        .month_U8 = 0,
        .day_U8 = 0,
        .hour_U8 = 0,
        .minute_U8 = 0,
        .second_U8 = 0,
    },
    .ti_us_timestamp = 0,
    .s_sentOnCan_U8 = 0,
    .count_U8 = 0,
};

static int64_t (helper_ti_us_readSystemTimeCallback_S64)(void)
{
    static int64_t time = 0;
    return time++;
}

static tVARS_TIMEDATA_STR (helper_ti_readCurrentGlobalTimeCallback_S64)(void)
{
    static tVARS_TIMEDATA_STR timedate = {
        .year_U16 = 0,
        .month_U8 = 0,
        .day_U8 = 0,
        .hour_U8 = 0,
        .minute_U8 = 0,
        .second_U8 = 0,
    };
    timedate.second_U8++;
    return timedate;
}

static void testErrhCallback(tERRH_ERRORTYPE_E ErrorLvl, uint32_t ModuleId, uint32_t InstanceId, uint32_t ApiId, uint32_t ErrorId)
{
    lastErrorCode.moduleId = ModuleId;
    lastErrorCode.instanceId = InstanceId;
    lastErrorCode.apiId = ApiId;
    lastErrorCode.errorId = ErrorId;
    lastErrorCode.errorLvl = ErrorLvl;
    lastErrorCode.ti_globalTime = helper_ti_readCurrentGlobalTimeCallback_S64();
    lastErrorCode.ti_us_timestamp = helper_ti_us_readSystemTimeCallback_S64();
    lastErrorCode.s_sentOnCan_U8 = 1;
    lastErrorCode.count_U8 = 1;

    if (TEST_NR_MAX_REPORTS_U32 > reportCount_U32)
    {
        reports_astr[reportCount_U32].level_E = ErrorLvl;
        reports_astr[reportCount_U32].moduleId_U32 = ModuleId;
        reports_astr[reportCount_U32].instanceId_U32 = InstanceId;
        reports_astr[reportCount_U32].apiId_U32 = ApiId;
        reports_astr[reportCount_U32].errorId_U32 = ErrorId;
        reportCount_U32++;
    }
}

void test_errh_setUp(void)
{
    static tERRH_INITDATA_STR errhInit =
    {
        .ti_us_readSystemTimeCallback_S64 = helper_ti_us_readSystemTimeCallback_S64,
        .ti_readCurrentGlobalTimeCallback_S64 = helper_ti_readCurrentGlobalTimeCallback_S64,
        .reportErrorCallback = testErrhCallback,
    };
    errh_init(&errhInit);   // reports that the module is initialized already when a suite runs several tests

    lastErrorCode = {0};
    reportCount_U32 = 0;
}

void test_errh_tearDown(void)
{
    lastErrorCode.moduleId = 0;
    lastErrorCode.instanceId = 0;
    lastErrorCode.apiId = 0;
    lastErrorCode.errorId = 0;
    lastErrorCode.errorLvl = ERRH_ERRORTYPE_UNDEF;
    lastErrorCode.count_U8 = 0;
}

tU32 test_errh_getReportCount(void)
{
    return reportCount_U32;
}

tTEST_ERRHREPORT_STR test_errh_getReport(tU32 index)
{
    tTEST_ERRHREPORT_STR empty_str = {};
    return (index < reportCount_U32) ? reports_astr[index] : empty_str;
}

void test_errh_isLastErrorAsExpected(tERRH_ERRORDATA_STR expected)
{
    tB asExpected = true;
    char text[256] = {0};
    tU8 textPos = 0;

    if (expected.moduleId != lastErrorCode.moduleId)
    {
        asExpected = false;
        textPos += sprintf(&text[textPos], "Module ID expected %u, was %u | ", expected.moduleId, lastErrorCode.moduleId);
    }
    if (expected.instanceId != lastErrorCode.instanceId)
    {
        asExpected = false;
        textPos += sprintf(&text[textPos], "Instance ID expected %u, was %u | ", expected.instanceId, lastErrorCode.instanceId);
    }
    if (expected.apiId != lastErrorCode.apiId)
    {
        asExpected = false;
        textPos += sprintf(&text[textPos], "API ID expected %u, was %u | ", expected.apiId, lastErrorCode.apiId);
    }
    if (expected.errorId != lastErrorCode.errorId)
    {
        asExpected = false;
        textPos += sprintf(&text[textPos], "Error ID expected %u, was %u | ", expected.errorId, lastErrorCode.errorId);
    }
    if (expected.errorLvl != lastErrorCode.errorLvl)
    {
        asExpected = false;
        textPos += sprintf(&text[textPos], "Error Level expected %u, was %u | ", expected.errorLvl, lastErrorCode.errorLvl);
    }

    UNITY_TEST_ASSERT(asExpected, __LINE__, text);
}

char* errorline(const char* text_form, ...) {
    static char buffer[1024];
    va_list args;
    va_start(args, text_form);
    vsnprintf(buffer, sizeof(buffer), text_form, args);
    va_end(args);
    return buffer;
}

tU32 extract_u32_from_bytes(const tU8* data)
{
    return ((tU32)data[0]) |
           ((tU32)data[1] << 8) |
           ((tU32)data[2] << 16) |
           ((tU32)data[3] << 24);
}

// Fake platform for the RTDB platform module

static tB lockFails_B = false;
static tU32 nr_lockAttempts_U32 = 0;
static tU32 lockDepth_U32 = 0;
static tU32 maxLockDepth_U32 = 0;
static tU32 nr_crcCalls_U32 = 0;
static tU32 ti_ms_now_U32 = 0;

static tB rtdp_lock_callback(void)
{
    nr_lockAttempts_U32++;
    if (lockFails_B)
    {
        return false;
    }
    lockDepth_U32++;
    if (lockDepth_U32 > maxLockDepth_U32)
    {
        maxLockDepth_U32 = lockDepth_U32;
    }
    return true;
}

static void rtdp_unlock_callback(void)
{
    if (0 < lockDepth_U32)
    {
        lockDepth_U32--;
    }
}

static tU32 rtdp_crc_callback(tU32 crc_U32, const tU8* data_U8, tU32 length_U32)
{
    nr_crcCalls_U32++;
    return rtdb::softwareCRC(crc_U32, data_U8, length_U32);
}

static tU32 rtdp_ti_ms_readTime_callback(void)
{
    return ti_ms_now_U32;
}

void test_rtdp_init(void)
{
    lockFails_B = false;
    nr_lockAttempts_U32 = 0;
    lockDepth_U32 = 0;
    maxLockDepth_U32 = 0;
    nr_crcCalls_U32 = 0;
    ti_ms_now_U32 = 0;

    tRTDP_INITDATA_STR rtdpInit =
    {
        .lock_callback = rtdp_lock_callback,
        .unlock_callback = rtdp_unlock_callback,
        .crc_callback = rtdp_crc_callback,
        .ti_ms_readTime_callback = rtdp_ti_ms_readTime_callback,
    };
    rtdp_init(&rtdpInit);
}

void test_rtdp_deinit(void)
{
    rtdp_deinit();
}

void test_rtdp_setLockFails(tB fails)
{
    lockFails_B = fails;
}

tU32 test_rtdp_getLockCount(void)
{
    return nr_lockAttempts_U32;
}

tU32 test_rtdp_getMaxLockDepth(void)
{
    return maxLockDepth_U32;
}

tU32 test_rtdp_getCrcCallCount(void)
{
    return nr_crcCalls_U32;
}

void test_rtdp_setTime(tU32 ti_ms)
{
    ti_ms_now_U32 = ti_ms;
}

void test_rtdp_advanceTime(tU32 ti_ms)
{
    ti_ms_now_U32 += ti_ms;
}

void setUp(void) {
    test_errh_setUp();
    test_rtdp_init();
}

void tearDown(void) {
    test_rtdp_deinit();
    test_errh_tearDown();
}