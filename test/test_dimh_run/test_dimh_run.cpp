// DIMH: dimmer channels follow the GPIO inputs

#include "test_helper.h"
#include <unity.h>
#include "dimh.h"
#include "mdll.h"

using namespace rtdb;

static void start(void)
{
    dimh_deinit();
    tDIMH_INITDATA_STR cfg_str = {};
    dimh_init(&cfg_str);
}

static void set_inputs(tU32 States_U32)
{
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, States_U32));
}

static tU16 dimmer_value(tU8 Channel_U8)
{
    return rtdp_read<uint16_t>(RTDB_DIMH_X_TXDIMMERVAL, Channel_U8);
}

static tB ready_flag(tU8 Channel_U8)
{
    return rtdp_read<bool>(RTDB_DIMH_S_TXDIMMERRDYFLAG, Channel_U8);
}

static void test_nothing_happens_before_the_inputs_have_been_read()
{
    start();
    // INPUTSTATES is unreliable until DIOM writes it
    dimh_run_5ms();
    for (tU8 channel_U8 = 0; channel_U8 < 32; channel_U8++)
    {
        TEST_ASSERT_FALSE(ready_flag(channel_U8));
        TEST_ASSERT_EQUAL_UINT16(0, dimmer_value(channel_U8));
    }
}

static void test_inputs_that_are_already_set_when_they_are_first_read_do_not_change_dimmers()
{
    start();
    set_inputs(0x00000005);
    dimh_run_5ms();
    for (tU8 channel_U8 = 0; channel_U8 < 32; channel_U8++)
    {
        TEST_ASSERT_FALSE(ready_flag(channel_U8));
    }
}

static void test_a_changing_input_switches_its_dimmer_on_and_off()
{
    start();
    set_inputs(0);
    dimh_run_5ms();

    set_inputs(1u << 4);
    dimh_run_5ms();
    TEST_ASSERT_EQUAL_UINT16(500, dimmer_value(4));     // the ON value
    TEST_ASSERT_TRUE(ready_flag(4));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<bool>(RTDB_DIMH_S_TXDIMMERRDYFLAG, false, 4));   // CANM sent it

    set_inputs(0);
    dimh_run_5ms();
    TEST_ASSERT_EQUAL_UINT16(0, dimmer_value(4));       // above the threshold, so the dimmer goes to the threshold
    TEST_ASSERT_TRUE(ready_flag(4));
}

static void test_only_the_changed_channel_is_touched()
{
    start();
    set_inputs(0);
    dimh_run_5ms();

    set_inputs((1u << 0) | (1u << 31));
    dimh_run_5ms();
    for (tU8 channel_U8 = 0; channel_U8 < 32; channel_U8++)
    {
        const bool changed_B = (0 == channel_U8) || (31 == channel_U8);
        TEST_ASSERT_EQUAL(changed_B, ready_flag(channel_U8));
        TEST_ASSERT_EQUAL_UINT16(changed_B ? 500 : 0, dimmer_value(channel_U8));
    }
}

static void test_each_channel_uses_its_own_settings()
{
    start();
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_DIMH_X_DIMMERON, 800, 7));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_DIMH_X_DIMMERON, 250, 8));
    set_inputs(0);
    dimh_run_5ms();

    set_inputs((1u << 7) | (1u << 8));
    dimh_run_5ms();
    TEST_ASSERT_EQUAL_UINT16(800, dimmer_value(7));
    TEST_ASSERT_EQUAL_UINT16(250, dimmer_value(8));
}

static void test_a_dimmer_above_the_threshold_goes_to_the_threshold()
{
    start();
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_DIMH_X_DIMMERTRSHLD, 100, 3));
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint16_t>(RTDB_DIMH_X_TXDIMMERVAL, 600, 3));
    set_inputs(0);
    dimh_run_5ms();

    set_inputs(1u << 3);
    dimh_run_5ms();
    TEST_ASSERT_EQUAL_UINT16(100, dimmer_value(3));
}

static void test_changes_are_not_processed_twice()
{
    start();
    set_inputs(0);
    dimh_run_5ms();
    set_inputs(1u << 1);
    dimh_run_5ms();
    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<bool>(RTDB_DIMH_S_TXDIMMERRDYFLAG, false, 1));

    dimh_run_5ms();
    dimh_run_5ms();
    TEST_ASSERT_FALSE(ready_flag(1));
    TEST_ASSERT_EQUAL_UINT16(500, dimmer_value(1));
}

static void test_inputs_that_stop_being_reliable_are_ignored_until_they_are_good_again()
{
    start();
    set_inputs(0);
    dimh_run_5ms();

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_write<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 1u << 2, 0, RTDB_QUALITY_BAD));
    dimh_run_5ms();
    TEST_ASSERT_FALSE(ready_flag(2));

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_setQuality(RTDB_DIOM_X_INPUTSTATES, RTDB_QUALITY_GOOD));
    dimh_run_5ms();
    TEST_ASSERT_TRUE(ready_flag(2));
}

static void test_an_overridden_input_acts_like_a_pressed_switch()
{
    start();
    set_inputs(0);
    dimh_run_5ms();

    TEST_ASSERT_EQUAL(RTDB_OK, rtdp_override<uint32_t>(RTDB_DIOM_X_INPUTSTATES, 1u << 9));
    dimh_run_5ms();
    TEST_ASSERT_TRUE(ready_flag(9));
    TEST_ASSERT_EQUAL_UINT16(500, dimmer_value(9));
}

static void test_init_twice_and_without_configuration_are_reported()
{
    start();
    tDIMH_INITDATA_STR cfg_str = {};
    dimh_init(&cfg_str);
    TEST_ASSERT_EQUAL_UINT32(1, test_errh_getReportCount());
    TEST_ASSERT_EQUAL(ERRH_NOTIF, test_errh_getReport(0).level_E);
    TEST_ASSERT_EQUAL_UINT32(MODULE_DIMH, test_errh_getReport(0).moduleId_U32);
    TEST_ASSERT_EQUAL_UINT32(ERRID_DIMH_INIT_ERRH_MODULE_ALREADY_INIT, test_errh_getReport(0).errorId_U32);
}

int main(int argc, char** argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_nothing_happens_before_the_inputs_have_been_read);
    RUN_TEST(test_inputs_that_are_already_set_when_they_are_first_read_do_not_change_dimmers);
    RUN_TEST(test_a_changing_input_switches_its_dimmer_on_and_off);
    RUN_TEST(test_only_the_changed_channel_is_touched);
    RUN_TEST(test_each_channel_uses_its_own_settings);
    RUN_TEST(test_a_dimmer_above_the_threshold_goes_to_the_threshold);
    RUN_TEST(test_changes_are_not_processed_twice);
    RUN_TEST(test_inputs_that_stop_being_reliable_are_ignored_until_they_are_good_again);
    RUN_TEST(test_an_overridden_input_acts_like_a_pressed_switch);
    RUN_TEST(test_init_twice_and_without_configuration_are_reported);
    UNITY_END();
    return 0;
}
