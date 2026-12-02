#include <unity.h>
#include "mbcm_relay.h"
#include "../../src/crcm/crcm.cpp"

static void test_response_validation()
{
    tU8 writeResponse_aU8[] = {0x01, 0x0F, 0x00, 0x00, 0x00, 0x08, 0x54, 0x0D};
    TEST_ASSERT_TRUE(mbcm_relayResponseValid(writeResponse_aU8, sizeof(writeResponse_aU8), 1, 0x0F));
    TEST_ASSERT_FALSE(mbcm_relayResponseValid(writeResponse_aU8, 5, 1, 0x0F));
    TEST_ASSERT_FALSE(mbcm_relayResponseValid(writeResponse_aU8, sizeof(writeResponse_aU8), 2, 0x0F));
    TEST_ASSERT_FALSE(mbcm_relayResponseValid(writeResponse_aU8, sizeof(writeResponse_aU8), 1, 0x01));
    writeResponse_aU8[5] = 7;
    TEST_ASSERT_FALSE(mbcm_relayResponseValid(writeResponse_aU8, sizeof(writeResponse_aU8), 1, 0x0F));
    writeResponse_aU8[5] = 8;
    writeResponse_aU8[7] ^= 1;
    TEST_ASSERT_FALSE(mbcm_relayResponseValid(writeResponse_aU8, sizeof(writeResponse_aU8), 1, 0x0F));

    tU8 readResponse_aU8[] = {1, 1, 1, 0xA5, 0, 0};
    const tU16 crc_U16 = crcm_CRC16_Modbus(readResponse_aU8, 4);
    readResponse_aU8[4] = crc_U16 >> 8;
    readResponse_aU8[5] = crc_U16 & 0xFF;
    TEST_ASSERT_TRUE(mbcm_relayResponseValid(readResponse_aU8, sizeof(readResponse_aU8), 1, 0x01));
    readResponse_aU8[2] = 2;
    TEST_ASSERT_FALSE(mbcm_relayResponseValid(readResponse_aU8, sizeof(readResponse_aU8), 1, 0x01));
}

static void test_noisy_and_split_responses()
{
    tU8 buffer_aU8[MBCM_RELAY_RESPONSE_BUFFER_SIZE_U32] = {};
    tU32 length_U32 = 0;
    const tU8 write_aU8[] = {0xE0, 0x01, 0x0F, 0x00, 0x00, 0x00, 0x08, 0x54, 0x0D, 0xFF};
    TEST_ASSERT_EQUAL(MBCM_RELAY_RESPONSE_PENDING,
                      mbcm_relayResponseAppend(buffer_aU8, length_U32, write_aU8, 8, 1, 0x0F));
    TEST_ASSERT_EQUAL(MBCM_RELAY_RESPONSE_VALID,
                      mbcm_relayResponseAppend(buffer_aU8, length_U32, write_aU8 + 8, 2, 1, 0x0F));
    TEST_ASSERT_EQUAL_UINT32(8, length_U32);
    TEST_ASSERT_EQUAL_MEMORY(write_aU8 + 1, buffer_aU8, 8);

    length_U32 = 0;
    const tU8 read_aU8[] = {0xFF, 0x01, 0x01, 0x01, 0x05, 0x91, 0x8B, 0xFE};
    TEST_ASSERT_EQUAL(MBCM_RELAY_RESPONSE_VALID,
                      mbcm_relayResponseAppend(buffer_aU8, length_U32, read_aU8, sizeof(read_aU8), 1, 0x01));
    TEST_ASSERT_EQUAL_UINT32(6, length_U32);
    TEST_ASSERT_EQUAL_MEMORY(read_aU8 + 1, buffer_aU8, 6);
}

static void test_invalid_candidates_and_long_noise()
{
    tU8 buffer_aU8[MBCM_RELAY_RESPONSE_BUFFER_SIZE_U32] = {};
    tU32 length_U32 = 0;
    tU8 invalid_aU8[] = {
        0x02, 0x01, 0x01, 0x05, 0, 0,
        0x01, 0x01, 0x01, 0x05, 0x91, 0x8A,
        0x01, 0x01, 0x02, 0x05, 0, 0,
        0x01, 0x02, 0x01, 0x05, 0, 0,
    };
    for (tU32 offset_U32 = 0; offset_U32 < sizeof(invalid_aU8); offset_U32 += 6)
    {
        if (offset_U32 == 6) continue;
        const tU16 crc_U16 = crcm_CRC16_Modbus(invalid_aU8 + offset_U32, 4);
        invalid_aU8[offset_U32 + 4] = crc_U16 >> 8;
        invalid_aU8[offset_U32 + 5] = crc_U16 & 0xFF;
    }
    TEST_ASSERT_EQUAL(MBCM_RELAY_RESPONSE_PENDING,
                      mbcm_relayResponseAppend(buffer_aU8, length_U32, invalid_aU8, sizeof(invalid_aU8), 1, 0x01));
    tU8 noise_aU8[80];
    memset(noise_aU8, 0xFF, sizeof(noise_aU8));
    TEST_ASSERT_EQUAL(MBCM_RELAY_RESPONSE_PENDING,
                      mbcm_relayResponseAppend(buffer_aU8, length_U32, noise_aU8, sizeof(noise_aU8), 1, 0x01));
    TEST_ASSERT_EQUAL_UINT32(MBCM_RELAY_RESPONSE_BUFFER_SIZE_U32, length_U32);
    const tU8 read_aU8[] = {0x01, 0x01, 0x01, 0x05, 0x91, 0x8B};
    TEST_ASSERT_EQUAL(MBCM_RELAY_RESPONSE_PENDING,
                      mbcm_relayResponseAppend(buffer_aU8, length_U32, read_aU8, 3, 1, 0x01));
    TEST_ASSERT_EQUAL(MBCM_RELAY_RESPONSE_VALID,
                      mbcm_relayResponseAppend(buffer_aU8, length_U32, read_aU8 + 3, 3, 1, 0x01));
    TEST_ASSERT_EQUAL_MEMORY(read_aU8, buffer_aU8, sizeof(read_aU8));
}

static void test_exception_requires_matching_address_and_crc()
{
    tU8 buffer_aU8[MBCM_RELAY_RESPONSE_BUFFER_SIZE_U32] = {};
    tU32 length_U32 = 0;
    tU8 exception_aU8[] = {0x01, 0x81, 0x02, 0, 0};
    tU16 crc_U16 = crcm_CRC16_Modbus(exception_aU8, 3);
    exception_aU8[3] = crc_U16 >> 8;
    exception_aU8[4] = crc_U16 & 0xFF;
    exception_aU8[4] ^= 1;
    TEST_ASSERT_EQUAL(MBCM_RELAY_RESPONSE_PENDING,
                      mbcm_relayResponseAppend(buffer_aU8, length_U32, exception_aU8, 5, 1, 0x01));
    exception_aU8[4] ^= 1;
    TEST_ASSERT_EQUAL(MBCM_RELAY_RESPONSE_PENDING,
                      mbcm_relayResponseAppend(buffer_aU8, length_U32, exception_aU8, 5, 2, 0x01));
    TEST_ASSERT_EQUAL(MBCM_RELAY_RESPONSE_PENDING,
                      mbcm_relayResponseAppend(buffer_aU8, length_U32, exception_aU8, 5, 1, 0x0F));
    TEST_ASSERT_EQUAL(MBCM_RELAY_RESPONSE_PENDING,
                      mbcm_relayResponseAppend(buffer_aU8, length_U32, exception_aU8, 3, 1, 0x01));
    TEST_ASSERT_EQUAL(MBCM_RELAY_RESPONSE_EXCEPTION,
                      mbcm_relayResponseAppend(buffer_aU8, length_U32, exception_aU8 + 3, 2, 1, 0x01));
    TEST_ASSERT_EQUAL_MEMORY(exception_aU8, buffer_aU8, 5);
}

static void test_timeout_and_retry_backoff()
{
    tMBCM_RELAYBOARD_STR board_str;
    board_str.known_B = true;
    board_str.failed(1000);
    TEST_ASSERT_FALSE(board_str.known_B);
    TEST_ASSERT_EQUAL_UINT32(20, board_str.timeoutMs_U32);
    TEST_ASSERT_EQUAL_UINT32(250, board_str.retryMs_U32);
    TEST_ASSERT_EQUAL_INT64(251000, board_str.retryAtUs_S64);
    board_str.failed(251000);
    TEST_ASSERT_EQUAL_UINT32(20, board_str.timeoutMs_U32);
    TEST_ASSERT_EQUAL_UINT32(500, board_str.retryMs_U32);
    for (tU8 i_U8 = 0; i_U8 < 10; i_U8++) board_str.failed(1000000);
    TEST_ASSERT_EQUAL_UINT32(20, board_str.timeoutMs_U32);
    TEST_ASSERT_EQUAL_UINT32(5000, board_str.retryMs_U32);

    board_str.succeeded(20);
    TEST_ASSERT_EQUAL_UINT32(20, board_str.timeoutMs_U32);
    TEST_ASSERT_EQUAL_UINT32(0, board_str.retryMs_U32);
    TEST_ASSERT_EQUAL_INT64(0, board_str.retryAtUs_S64);
    board_str.succeeded(20);
    TEST_ASSERT_EQUAL_UINT32(20, board_str.timeoutMs_U32);
    board_str.succeeded(2);
    board_str.succeeded(2);
    board_str.succeeded(2);
    TEST_ASSERT_EQUAL_UINT32(10, board_str.timeoutMs_U32);
}

static void test_discovery_window_and_previously_seen_board()
{
    tMBCM_RELAYBOARD_STR board_str;
    TEST_ASSERT_TRUE(board_str.shouldPoll(MBCM_RELAY_DISCOVERY_END_US_S64 - 1));
    TEST_ASSERT_FALSE(board_str.shouldPoll(MBCM_RELAY_DISCOVERY_END_US_S64));
    board_str.succeeded(2);
    board_str.failed(MBCM_RELAY_DISCOVERY_END_US_S64);
    TEST_ASSERT_FALSE(board_str.shouldPoll(MBCM_RELAY_DISCOVERY_END_US_S64 + 249999));
    TEST_ASSERT_TRUE(board_str.shouldPoll(MBCM_RELAY_DISCOVERY_END_US_S64 + 250000));
}

int main(int argc, char** argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_response_validation);
    RUN_TEST(test_noisy_and_split_responses);
    RUN_TEST(test_invalid_candidates_and_long_noise);
    RUN_TEST(test_exception_requires_matching_address_and_crc);
    RUN_TEST(test_timeout_and_retry_backoff);
    RUN_TEST(test_discovery_window_and_previously_seen_board);
    return UNITY_END();
}
