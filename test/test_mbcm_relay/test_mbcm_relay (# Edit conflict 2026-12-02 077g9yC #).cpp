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
    TEST_ASSERT_TRUE(board_str.shouldPoll(2999999));
    TEST_ASSERT_FALSE(board_str.shouldPoll(3000000));
    board_str.succeeded(2);
    board_str.failed(MBCM_RELAY_DISCOVERY_END_US_S64);
    TEST_ASSERT_FALSE(board_str.shouldPoll(MBCM_RELAY_DISCOVERY_END_US_S64 + 249999));
    TEST_ASSERT_TRUE(board_str.shouldPoll(MBCM_RELAY_DISCOVERY_END_US_S64 + 250000));
}

int main(int argc, char** argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_response_validation);
    RUN_TEST(test_timeout_and_retry_backoff);
    RUN_TEST(test_discovery_window_and_previously_seen_board);
    return UNITY_END();
}
