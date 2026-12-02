#include <unity.h>
#include "mbcm_meter.h"
#include "../../src/crcm/crcm.cpp"

static void set_crc(tU8* frame_pU8, tU32 length_U32)
{
    const tU16 crc_U16 = crcm_CRC16_Modbus(frame_pU8, length_U32 - 2);
    frame_pU8[length_U32 - 2] = crc_U16 >> 8;
    frame_pU8[length_U32 - 1] = crc_U16 & 0xFF;
}

static void test_meter_response_with_noise_and_split_chunks()
{
    tU8 frame_aU8[] = {1, 4, 4, 0x43, 0x66, 0x33, 0x33, 0, 0};
    set_crc(frame_aU8, sizeof(frame_aU8));
    tU8 input_aU8[12] = {0xFF, 0xE0};
    memcpy(input_aU8 + 2, frame_aU8, sizeof(frame_aU8));
    input_aU8[11] = 0xFE;
    tU8 buffer_aU8[MBCM_MODBUS_RESPONSE_BUFFER_SIZE_U32] = {};
    tU32 length_U32 = 0;
    TEST_ASSERT_EQUAL(MBCM_RESPONSE_PENDING, mbcm_responseAppend(buffer_aU8, length_U32, input_aU8, 8,
                                                                1, 4, 9, mbcm_meterResponseValid));
    TEST_ASSERT_EQUAL(MBCM_RESPONSE_VALID, mbcm_responseAppend(buffer_aU8, length_U32, input_aU8 + 8, 4,
                                                              1, 4, 9, mbcm_meterResponseValid));
    TEST_ASSERT_EQUAL_UINT32(9, length_U32);
    TEST_ASSERT_EQUAL_MEMORY(frame_aU8, buffer_aU8, sizeof(frame_aU8));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 230.2f, mbcm_meterResponseValue(buffer_aU8));
}

static void test_invalid_meter_frames_and_buffer_rollover()
{
    tU8 buffer_aU8[MBCM_MODBUS_RESPONSE_BUFFER_SIZE_U32] = {};
    tU32 length_U32 = 0;
    tU8 frame_aU8[] = {1, 4, 4, 0x43, 0x66, 0x33, 0x33, 0, 0};
    set_crc(frame_aU8, sizeof(frame_aU8));
    frame_aU8[8] ^= 1;
    TEST_ASSERT_EQUAL(MBCM_RESPONSE_PENDING, mbcm_responseAppend(buffer_aU8, length_U32, frame_aU8, 9,
                                                                1, 4, 9, mbcm_meterResponseValid));
    frame_aU8[8] ^= 1;
    TEST_ASSERT_EQUAL(MBCM_RESPONSE_PENDING, mbcm_responseAppend(buffer_aU8, length_U32, frame_aU8, 9,
                                                                2, 4, 9, mbcm_meterResponseValid));
    frame_aU8[1] = 3;
    set_crc(frame_aU8, sizeof(frame_aU8));
    TEST_ASSERT_EQUAL(MBCM_RESPONSE_PENDING, mbcm_responseAppend(buffer_aU8, length_U32, frame_aU8, 9,
                                                                1, 4, 9, mbcm_meterResponseValid));
    frame_aU8[1] = 4;
    frame_aU8[2] = 2;
    set_crc(frame_aU8, sizeof(frame_aU8));
    TEST_ASSERT_EQUAL(MBCM_RESPONSE_PENDING, mbcm_responseAppend(buffer_aU8, length_U32, frame_aU8, 9,
                                                                1, 4, 9, mbcm_meterResponseValid));
    tU8 noise_aU8[80];
    memset(noise_aU8, 0xFF, sizeof(noise_aU8));
    TEST_ASSERT_EQUAL(MBCM_RESPONSE_PENDING, mbcm_responseAppend(buffer_aU8, length_U32, noise_aU8, sizeof(noise_aU8),
                                                                1, 4, 9, mbcm_meterResponseValid));
    TEST_ASSERT_EQUAL_UINT32(MBCM_MODBUS_RESPONSE_BUFFER_SIZE_U32, length_U32);
    frame_aU8[2] = 4;
    set_crc(frame_aU8, sizeof(frame_aU8));
    TEST_ASSERT_EQUAL(MBCM_RESPONSE_VALID, mbcm_responseAppend(buffer_aU8, length_U32, frame_aU8, 9,
                                                              1, 4, 9, mbcm_meterResponseValid));
}

static void test_meter_exception_requires_matching_address_and_crc()
{
    tU8 frame_aU8[] = {1, 0x84, 2, 0, 0};
    set_crc(frame_aU8, sizeof(frame_aU8));
    tU8 buffer_aU8[MBCM_MODBUS_RESPONSE_BUFFER_SIZE_U32] = {};
    tU32 length_U32 = 0;
    frame_aU8[4] ^= 1;
    TEST_ASSERT_EQUAL(MBCM_RESPONSE_PENDING, mbcm_responseAppend(buffer_aU8, length_U32, frame_aU8, 5,
                                                                1, 4, 9, mbcm_meterResponseValid));
    frame_aU8[4] ^= 1;
    TEST_ASSERT_EQUAL(MBCM_RESPONSE_PENDING, mbcm_responseAppend(buffer_aU8, length_U32, frame_aU8, 5,
                                                                2, 4, 9, mbcm_meterResponseValid));
    TEST_ASSERT_EQUAL(MBCM_RESPONSE_EXCEPTION, mbcm_responseAppend(buffer_aU8, length_U32, frame_aU8, 5,
                                                                  1, 4, 9, mbcm_meterResponseValid));
}

static void test_discovery_and_retry_selection()
{
    tMBCM_METER_STR meters_astr[20] = {};
    tU8 selected_U8 = 0;
    meters_astr[0].succeeded(20);
    for (tU8 discovery_U8 = 0; discovery_U8 < 20; discovery_U8++)
    {
        TEST_ASSERT_TRUE(mbcm_meterSelect(meters_astr, 20, discovery_U8, 0, 9000000, selected_U8));
        TEST_ASSERT_EQUAL_UINT8(discovery_U8, selected_U8);
    }
    meters_astr[5].succeeded(40);
    meters_astr[0].failed(1000);
    TEST_ASSERT_TRUE(mbcm_meterSelect(meters_astr, 20, 20, 0, 250999, selected_U8));
    TEST_ASSERT_EQUAL_UINT8(5, selected_U8);
    TEST_ASSERT_TRUE(mbcm_meterSelect(meters_astr, 20, 20, 0, 251000, selected_U8));
    TEST_ASSERT_EQUAL_UINT8(0, selected_U8);
    meters_astr[5].failed(1000);
    TEST_ASSERT_FALSE(mbcm_meterSelect(meters_astr, 20, 20, 0, 250999, selected_U8));
}

static void test_meter_timeout_backoff_and_reading_order()
{
    tMBCM_METER_STR meter_str;
    meter_str.succeeded(10);
    meter_str.succeeded(10);
    TEST_ASSERT_EQUAL_UINT32(25, meter_str.timeoutMs_U32);
    meter_str.readingsMask_U32 = 1;
    meter_str.failed(1000);
    TEST_ASSERT_EQUAL_UINT32(0, meter_str.readingsMask_U32);
    TEST_ASSERT_EQUAL_UINT32(50, meter_str.timeoutMs_U32);
    TEST_ASSERT_EQUAL_INT64(251000, meter_str.retryAtUs_S64);
    meter_str.failed(251000);
    TEST_ASSERT_EQUAL_UINT32(100, meter_str.timeoutMs_U32);
    for (tU8 i_U8 = 0; i_U8 < 10; i_U8++) meter_str.failed(1000000);
    TEST_ASSERT_EQUAL_UINT32(5000, meter_str.retryMs_U32);
    meter_str.succeeded(80);
    TEST_ASSERT_EQUAL_UINT32(100, meter_str.timeoutMs_U32);
    TEST_ASSERT_EQUAL_UINT32(0, meter_str.retryMs_U32);
    for (tU8 i_U8 = 0; i_U8 < MBCM_METER_READING_COUNT_U32; i_U8++) meter_str.advanceReading();
    TEST_ASSERT_EQUAL_UINT8(0, meter_str.nextReading_U8);
}

int main(int argc, char** argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_meter_response_with_noise_and_split_chunks);
    RUN_TEST(test_invalid_meter_frames_and_buffer_rollover);
    RUN_TEST(test_meter_exception_requires_matching_address_and_crc);
    RUN_TEST(test_discovery_and_retry_selection);
    RUN_TEST(test_meter_timeout_backoff_and_reading_order);
    return UNITY_END();
}
