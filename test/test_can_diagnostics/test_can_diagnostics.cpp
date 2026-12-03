#include "test_helper.h"
#include "canm.h"
#include "mdll.h"
#include <thread>
#include <vector>

static std::vector<tCANM_MSG> attempts;
static bool failSend = false;

static tB sendMessage(const tCANM_MSG* message)
{
    if (message->identifier == ERRH_CAN_ID_U32)
    {
        attempts.push_back(*message);
        return failSend;
    }
    return NO_ERROR;
}

static tB receiveMessage(tCANM_MSG*) { return true; }
static int64_t readTime() { return 0; }
static tVARS_TIMEDATA_STR readGlobalTime() { return {}; }
static void ignoreReport(tERRH_ERRORTYPE_E, uint32_t, uint32_t, uint32_t, uint32_t) {}

static void drain()
{
    tERRH_CANEVENT_STR event;
    while (errh_canPeek(event)) errh_canPop(event);
    attempts.clear();
    failSend = false;
}

static void test_layout_retry_and_repeated_occurrences()
{
    drain();
    errh_reportError(ERRH_ERROR_HIGH, MODULE_MBCM, 0x78563412, 0, 0x1234);
    errh_reportError(ERRH_ERROR_HIGH, MODULE_MBCM, 0x78563412, 0, 0x1234);
    failSend = true;
    canm_transceive_run_5ms();
    failSend = false;
    canm_transceive_run_5ms();
    canm_transceive_run_5ms();
    canm_transceive_run_5ms();
    TEST_ASSERT_EQUAL_UINT32(3, attempts.size());
    const uint8_t expected[] = {MODULE_MBCM, ERRH_ERROR_HIGH, 0x34, 0x12, 0x12, 0x34, 0x56, 0x78};
    for (const auto& message : attempts)
    {
        TEST_ASSERT_EQUAL_UINT8(8, message.data_length_code);
        TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, message.data, 8);
    }
}

static void test_overflow_reserve_and_loss_notification_fairness()
{
    drain();
    for (uint32_t i = 0; i < ERRH_CAN_QUEUE_CAPACITY_U32 - 8; ++i)
        errh_reportError(ERRH_NOTIF, MODULE_MBCM, i, 0, 1);
    errh_reportError(ERRH_WARNING, MODULE_MBCM, 0, 0, 2);
    for (uint32_t i = 0; i < 8; ++i)
        errh_reportError(ERRH_ERROR_CRITICAL, MODULE_MBCM, i, 0, 3);
    errh_reportError(ERRH_ERROR_CRITICAL, MODULE_MBCM, 0, 0, 3);

    tERRH_CANEVENT_STR event;
    TEST_ASSERT_TRUE(errh_canPeek(event));
    TEST_ASSERT_EQUAL_UINT16(ERRID_ERRH_CAN_QUEUE_OVERFLOW, event.errorId_U16);
    TEST_ASSERT_EQUAL_UINT32(2, event.instanceId_U32);
    errh_reportError(ERRH_WARNING, MODULE_MBCM, 0, 0, 2);
    errh_canPop(event);
    TEST_ASSERT_TRUE(errh_canPeek(event));
    TEST_ASSERT_EQUAL_UINT8(MODULE_MBCM, event.moduleId_U8);
    errh_canPop(event);
    TEST_ASSERT_TRUE(errh_canPeek(event));
    TEST_ASSERT_EQUAL_UINT16(ERRID_ERRH_CAN_QUEUE_OVERFLOW, event.errorId_U16);
    TEST_ASSERT_EQUAL_UINT32(1, event.instanceId_U32);
    errh_canPop(event);
    unsigned queued = 0, critical = 0;
    while (errh_canPeek(event))
    {
        ++queued;
        if (event.severity_U8 == ERRH_ERROR_CRITICAL) ++critical;
        errh_canPop(event);
    }
    TEST_ASSERT_EQUAL_UINT32(63, queued);
    TEST_ASSERT_EQUAL_UINT32(8, critical);
}

static void test_invalid_event_has_its_own_loss_notification()
{
    drain();
    errh_reportError(ERRH_WARNING, 256, 0, 0, 1);
    errh_reportError(ERRH_WARNING, MODULE_MBCM, 0, 0, 65536);
    tERRH_CANEVENT_STR event;
    TEST_ASSERT_TRUE(errh_canPeek(event));
    TEST_ASSERT_EQUAL_UINT8(MODULE_ERRH, event.moduleId_U8);
    TEST_ASSERT_EQUAL_UINT16(ERRID_ERRH_CAN_INVALID_EVENT, event.errorId_U16);
    TEST_ASSERT_EQUAL_UINT32(2, event.instanceId_U32);
    errh_canPop(event);
    TEST_ASSERT_FALSE(errh_canPeek(event));
}

static void test_concurrent_producers_keep_all_occurrences()
{
    drain();
    errh_deinit();
    tERRH_INITDATA_STR config = {readTime, readGlobalTime, ignoreReport};
    errh_init(&config);
    auto producer = [](uint32_t base)
    {
        for (uint32_t i = 0; i < 20; ++i)
            errh_reportError(ERRH_WARNING, MODULE_MBCM, base + i, 0, 1);
    };
    std::thread first(producer, 0);
    std::thread second(producer, 20);
    first.join();
    second.join();
    bool seen[40] = {};
    tERRH_CANEVENT_STR event;
    unsigned count = 0;
    while (errh_canPeek(event))
    {
        TEST_ASSERT_EQUAL_UINT8(MODULE_MBCM, event.moduleId_U8);
        TEST_ASSERT_LESS_THAN_UINT32(40, event.instanceId_U32);
        TEST_ASSERT_FALSE(seen[event.instanceId_U32]);
        seen[event.instanceId_U32] = true;
        ++count;
        errh_canPop(event);
    }
    TEST_ASSERT_EQUAL_UINT32(40, count);
    errh_deinit();
}

int main(int, char**)
{
    tCANM_INITDATA_STR config = {TEST_ti_ms_MAIN_FUNC_CYCLE_TIME_U32, sendMessage, receiveMessage};
    canm_init(&config);
    UNITY_BEGIN();
    RUN_TEST(test_layout_retry_and_repeated_occurrences);
    RUN_TEST(test_overflow_reserve_and_loss_notification_fairness);
    RUN_TEST(test_invalid_event_has_its_own_loss_notification);
    RUN_TEST(test_concurrent_producers_keep_all_occurrences);
    return UNITY_END();
}
