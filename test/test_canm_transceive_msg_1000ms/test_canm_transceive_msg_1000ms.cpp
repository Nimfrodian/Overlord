#include "test_helper.h"
#include "canm.h"
#include "mbcm_meter.h"
#include <cstring>
#include <vector>

static std::vector<tCANM_MSG> meterMessages;
static tB failSend_B = false;
static tU32 meterAttempts_U32 = 0;

static tB send(const tCANM_MSG* msg)
{
    if (msg->identifier >= 0x1F5 && msg->identifier < 0x1F5 + CANM_MAX_PWR_METERS_U32 * 11)
    {
        meterAttempts_U32++;
        if (failSend_B) return ERROR;
        meterMessages.push_back(*msg);
    }
    return NO_ERROR;
}

static tB receive(tCANM_MSG*) { return ERROR; }

static tF32 value(const tCANM_MSG& msg, tU8 index_U8)
{
    tU32 bits_U32 = 0;
    for (tU8 i_U8 = 0; i_U8 < 4; i_U8++)
    {
        bits_U32 |= static_cast<tU32>(msg.data[index_U8 * 4 + i_U8]) << (8 * i_U8);
    }
    tF32 result_F32;
    std::memcpy(&result_F32, &bits_U32, sizeof(result_F32));
    return result_F32;
}

static void test_fresh_pairs_and_unchanged_values()
{
    meterMessages.clear();
    tMBCM_METER_STR meter;
    meter.updateCanReading(0, 230.0f);
    TEST_ASSERT_TRUE(meter.queueCanPairs(2, canm_queueMeterPair));
    for (int i = 0; i < 201; i++) canm_transceive_run_5ms();
    TEST_ASSERT_EQUAL_UINT32(0, meterMessages.size());

    meter.updateCanReading(1, 2.5f);
    TEST_ASSERT_TRUE(meter.queueCanPairs(2, canm_queueMeterPair));
    canm_transceive_run_5ms();
    TEST_ASSERT_EQUAL_UINT32(1, meterMessages.size());
    TEST_ASSERT_EQUAL_HEX32(0x1F5 + 2 * 11, meterMessages[0].identifier);
    TEST_ASSERT_EQUAL_UINT8(8, meterMessages[0].data_length_code);
    TEST_ASSERT_EQUAL_FLOAT(230.0f, value(meterMessages[0], 0));
    TEST_ASSERT_EQUAL_FLOAT(2.5f, value(meterMessages[0], 1));

    meter.updateCanReading(1, 2.5f);
    TEST_ASSERT_TRUE(meter.queueCanPairs(2, canm_queueMeterPair));
    canm_transceive_run_5ms();
    TEST_ASSERT_EQUAL_UINT32(1, meterMessages.size());
    meter.updateCanReading(0, 230.0f);
    TEST_ASSERT_TRUE(meter.queueCanPairs(2, canm_queueMeterPair));
    canm_transceive_run_5ms();
    TEST_ASSERT_EQUAL_UINT32(2, meterMessages.size());
    TEST_ASSERT_EQUAL_FLOAT(230.0f, value(meterMessages[1], 0));
    TEST_ASSERT_EQUAL_FLOAT(2.5f, value(meterMessages[1], 1));
}

static void test_failure_resets_freshness_and_last_reading_is_single()
{
    meterMessages.clear();
    tMBCM_METER_STR meter;
    meter.updateCanReading(4, 12.0f);
    meter.failed(0);
    meter.updateCanReading(5, 13.0f);
    TEST_ASSERT_TRUE(meter.queueCanPairs(19, canm_queueMeterPair));
    canm_transceive_run_5ms();
    TEST_ASSERT_EQUAL_UINT32(0, meterMessages.size());
    meter.updateCanReading(4, 14.0f);
    meter.updateCanReading(20, 42.0f);
    TEST_ASSERT_TRUE(meter.queueCanPairs(19, canm_queueMeterPair));
    canm_transceive_run_5ms();
    canm_transceive_run_5ms();
    TEST_ASSERT_EQUAL_UINT32(2, meterMessages.size());
    TEST_ASSERT_EQUAL_HEX32(0x1F5 + 19 * 11 + 2, meterMessages[0].identifier);
    TEST_ASSERT_EQUAL_FLOAT(14.0f, value(meterMessages[0], 0));
    TEST_ASSERT_EQUAL_FLOAT(13.0f, value(meterMessages[0], 1));
    TEST_ASSERT_EQUAL_HEX32(0x1F5 + 19 * 11 + 10, meterMessages[1].identifier);
    TEST_ASSERT_EQUAL_FLOAT(42.0f, value(meterMessages[1], 0));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, value(meterMessages[1], 1));
}

static void test_retry_and_queue_backpressure()
{
    meterMessages.clear();
    meterAttempts_U32 = 0;
    tMBCM_METER_STR meter;
    meter.updateCanReading(0, 1.0f);
    meter.updateCanReading(1, 2.0f);
    TEST_ASSERT_TRUE(meter.queueCanPairs(0, canm_queueMeterPair));
    failSend_B = true;
    canm_transceive_run_5ms();
    canm_transceive_run_5ms();
    TEST_ASSERT_EQUAL_UINT32(2, meterAttempts_U32);
    TEST_ASSERT_EQUAL_UINT32(0, meterMessages.size());
    TEST_ASSERT_EQUAL_UINT32(1, test_errh_getReportCount());
    TEST_ASSERT_EQUAL_UINT32(ERRID_CANM_METER_TX_METER_SEND, test_errh_getReport(0).errorId_U32);
    failSend_B = false;
    canm_transceive_run_5ms();
    TEST_ASSERT_EQUAL_UINT32(1, meterMessages.size());
    TEST_ASSERT_EQUAL_FLOAT(1.0f, value(meterMessages[0], 0));
    TEST_ASSERT_EQUAL_FLOAT(2.0f, value(meterMessages[0], 1));

    for (int i = 0; i < 32; i++) TEST_ASSERT_TRUE(canm_queueMeterPair(0, 0, static_cast<tF32>(i), 0.0f));
    meter.updateCanReading(0, 3.0f);
    meter.updateCanReading(1, 4.0f);
    TEST_ASSERT_FALSE(meter.queueCanPairs(1, canm_queueMeterPair));
    TEST_ASSERT_TRUE(meter.canPairReady(0));
    meter.updateCanReading(0, 5.0f);
    canm_transceive_run_5ms();
    TEST_ASSERT_TRUE(meter.queueCanPairs(1, canm_queueMeterPair));
    TEST_ASSERT_FALSE(meter.canPairReady(0));
    for (int i = 0; i < 32; i++) canm_transceive_run_5ms();
    TEST_ASSERT_EQUAL_UINT32(34, meterMessages.size());
    TEST_ASSERT_EQUAL_HEX32(0x1F5 + 11, meterMessages.back().identifier);
    TEST_ASSERT_EQUAL_FLOAT(5.0f, value(meterMessages.back(), 0));
    TEST_ASSERT_EQUAL_FLOAT(4.0f, value(meterMessages.back(), 1));
}

int main(int argc, char** argv)
{
    UNITY_BEGIN();
    tCANM_INITDATA_STR config = {
        .ti_ms_taskDelay_U32 = TEST_ti_ms_MAIN_FUNC_CYCLE_TIME_U32,
        .canm_send_callback = send,
        .canm_receive_callback = receive,
    };
    canm_init(&config);
    RUN_TEST(test_fresh_pairs_and_unchanged_values);
    RUN_TEST(test_failure_resets_freshness_and_last_reading_is_single);
    RUN_TEST(test_retry_and_queue_backpressure);
    return UNITY_END();
}
