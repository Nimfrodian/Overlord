// Schema integrity: every variable of include/rtdb_vars.h is configured as the mapping from the old RTDB says.
// The expectations below are written down on purpose and independently of lib/rtdp/rtdp_config.cpp.

#include "test_helper.h"
#include <unity.h>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace rtdb;

typedef struct
{
    rtdb_id_t id_E;
    const char* name_pc;
    rtdb_type_t type_E;
    tU32 size_U32;
    double min_F64;
    double max_F64;
    double default_F64;
    const char* unit_pc;
    rtdb_quality_t quality_E;
} tTEST_EXPECTEDVAR_STR;

static const tTEST_EXPECTEDVAR_STR expected_astr[] =
{
    {RTDB_CANM_S_RXRELAYINVERTREQ,          "RXRELAYINVERTREQ",         RTDB_TYPE_BOOL,   128, 0, 1, 0, "", RTDB_QUALITY_UNRELIABLE},
    {RTDB_CANM_X_RXACTDIMMVAL,              "RXACTDIMMVAL",             RTDB_TYPE_UINT16,  32, 0, 1000, 0, "", RTDB_QUALITY_UNRELIABLE},
    {RTDB_CANM_S_TXGPIOSTATES,              "TXGPIOSTATES",             RTDB_TYPE_BOOL,    32, 0, 1, 0, "", RTDB_QUALITY_UNRELIABLE},
    {RTDB_CANM_S_TXRELAYSTATES,             "TXRELAYSTATES",            RTDB_TYPE_BOOL,   128, 0, 1, 0, "", RTDB_QUALITY_UNRELIABLE},

    {RTDB_DIMH_X_DIMMERTRSHLD,              "DIMMERTRSHLD",             RTDB_TYPE_UINT16,  32, 0, 1000, 0, "", RTDB_QUALITY_GOOD},
    {RTDB_DIMH_X_DIMMERON,                  "DIMMERON",                 RTDB_TYPE_UINT16,  32, 0, 1000, 500, "", RTDB_QUALITY_GOOD},
    {RTDB_DIMH_X_TXDIMMERVAL,               "TXDIMMERVAL",              RTDB_TYPE_UINT16,  32, 0, 1000, 0, "", RTDB_QUALITY_GOOD},
    {RTDB_DIMH_TI_MS_TXDIMMERTIME,          "TXDIMMERTIME",             RTDB_TYPE_UINT32,  32, 0, 4294967295.0, 1000, "ms", RTDB_QUALITY_GOOD},
    {RTDB_DIMH_S_TXDIMMERRDYFLAG,           "TXDIMMERRDYFLAG",          RTDB_TYPE_BOOL,    32, 0, 1, 0, "", RTDB_QUALITY_GOOD},

    {RTDB_DIOM_TI_US_COOLDOWNPERIOD,        "COOLDOWNPERIOD",           RTDB_TYPE_UINT32,   1, 10, 100000, 3000, "us", RTDB_QUALITY_GOOD},
    {RTDB_DIOM_TI_US_TASKTIME,              "TASKTIME",                 RTDB_TYPE_UINT32,   1, 10, 100000, 500, "us", RTDB_QUALITY_GOOD},
    {RTDB_DIOM_X_INPUTSTATES,               "INPUTSTATES",              RTDB_TYPE_UINT32,   1, 0, 4294967295.0, 0, "", RTDB_QUALITY_UNRELIABLE},

    {RTDB_MBCM_TI_US_TASKPERIODRELAY,       "TASKPERIODRELAY",          RTDB_TYPE_UINT32,   1, 10, 100000, 2000, "us", RTDB_QUALITY_GOOD},
    {RTDB_MBCM_TI_US_TASKPERIODPWRMETER,    "TASKPERIODPWRMETER",       RTDB_TYPE_UINT32,   1, 10, 1000000, 50000, "us", RTDB_QUALITY_GOOD},
    {RTDB_MBCM_X_DESIREDRELAYSTATES,        "DESIREDRELAYSTATES",       RTDB_TYPE_UINT8,   16, 0, 255, 0, "", RTDB_QUALITY_UNRELIABLE},
    {RTDB_MBCM_X_ACTUALRELAYSTATES,         "ACTUALRELAYSTATES",        RTDB_TYPE_UINT8,   16, 0, 255, 0, "", RTDB_QUALITY_UNRELIABLE},
};

static const tU32 nr_expected_U32 = sizeof(expected_astr) / sizeof(expected_astr[0]);

static void check_equal(double Expected_F64, double Actual_F64, UNITY_LINE_TYPE Line, const char* Message)
{
    // Unity's double assertions are disabled in this build
    UNITY_TEST_ASSERT(Expected_F64 == Actual_F64, Line, Message);
}

static double valueAsDouble(const rtdb_var_t& Var, const rtdb_value_t& Value)
{
    if (RTDB_TYPE_FLOAT == Var.type)
    {
        return Value.f;
    }
    return (RTDB_TYPE_INT8 == Var.type || RTDB_TYPE_INT16 == Var.type || RTDB_TYPE_INT32 == Var.type) ? (double) Value.i : (double) Value.u;
}

static void check_variable(const tTEST_EXPECTEDVAR_STR& Expected)
{
    rtdb_var_t var = {};
    char message[160];
    snprintf(message, sizeof(message), "Schema entry %s does not match the mapping", Expected.name_pc);

    UNITY_TEST_ASSERT_EQUAL_INT(RTDB_OK, rtdp_getMetadata(Expected.id_E, var), __LINE__, message);
    UNITY_TEST_ASSERT_EQUAL_INT(Expected.type_E, var.type, __LINE__, message);
    UNITY_TEST_ASSERT_EQUAL_UINT32(Expected.size_U32, var.size, __LINE__, message);
    check_equal(Expected.min_F64, valueAsDouble(var, var.minValue), __LINE__, message);
    check_equal(Expected.max_F64, valueAsDouble(var, var.maxValue), __LINE__, message);
    check_equal(Expected.default_F64, valueAsDouble(var, var.defValue), __LINE__, message);
    UNITY_TEST_ASSERT_EQUAL_STRING(Expected.unit_pc, var.unit, __LINE__, message);
    UNITY_TEST_ASSERT_EQUAL_INT(Expected.quality_E, var.quality, __LINE__, message);
    UNITY_TEST_ASSERT_EQUAL_INT(RTDB_CONTROL_NORMAL, var.controlType, __LINE__, message);
    UNITY_TEST_ASSERT_NOT_NULL(var.comment, __LINE__, message);
    UNITY_TEST_ASSERT(0 < strlen(var.comment), __LINE__, message);
}

static void test_schema_has_the_expected_number_of_variables()
{
    // 16 single variables and one per power meter
    TEST_ASSERT_EQUAL_UINT32(nr_expected_U32 + RTDB_MBCM_SDM120M_METER_COUNT, (tU32) RTDB_SIZE);
}

static void test_every_id_is_configured()
{
    for (tU32 id_U32 = 0; id_U32 < RTDB_SIZE; id_U32++)
    {
        rtdb_var_t var = {};
        UNITY_TEST_ASSERT_EQUAL_INT(RTDB_OK, rtdp_getMetadata((rtdb_id_t) id_U32, var), __LINE__, errorline("ID %u is not configured", id_U32));
        UNITY_TEST_ASSERT(0 < var.size, __LINE__, errorline("ID %u has no elements", id_U32));
    }
    tTEST_ERRHREPORT_STR firstReport_str = test_errh_getReport(0);
    UNITY_TEST_ASSERT_EQUAL_UINT32(0, test_errh_getReportCount(), __LINE__,
        errorline("first report: level %u module %u instance %u api %u error %u", firstReport_str.level_E, firstReport_str.moduleId_U32, firstReport_str.instanceId_U32, firstReport_str.apiId_U32, firstReport_str.errorId_U32));
}

static void test_variables_match_the_mapping()
{
    for (tU32 i_U32 = 0; i_U32 < nr_expected_U32; i_U32++)
    {
        check_variable(expected_astr[i_U32]);
    }
}

static void test_power_meter_variables_match_the_mapping()
{
    for (tU32 meter_U32 = 0; meter_U32 < RTDB_MBCM_SDM120M_METER_COUNT; meter_U32++)
    {
        tTEST_EXPECTEDVAR_STR expected_str = {(rtdb_id_t) (RTDB_MBCM_X_SDM120MREADINGS_0 + meter_U32), "SDM120MREADINGS", RTDB_TYPE_FLOAT, 21, -FLT_MAX, FLT_MAX, 0, "", RTDB_QUALITY_UNRELIABLE};
        check_variable(expected_str);
    }
}

static void test_defaults_are_the_initial_values()
{
    for (tU32 i_U32 = 0; i_U32 < nr_expected_U32; i_U32++)
    {
        const tTEST_EXPECTEDVAR_STR& expected_str = expected_astr[i_U32];
        for (tU32 element_U32 = 0; element_U32 < expected_str.size_U32; element_U32++)
        {
            double value_F64 = 0;
            switch (expected_str.type_E)
            {
                case RTDB_TYPE_BOOL:   value_F64 = rtdp_read<bool>(expected_str.id_E, element_U32); break;
                case RTDB_TYPE_UINT8:  value_F64 = rtdp_read<uint8_t>(expected_str.id_E, element_U32); break;
                case RTDB_TYPE_UINT16: value_F64 = rtdp_read<uint16_t>(expected_str.id_E, element_U32); break;
                default:               value_F64 = rtdp_read<uint32_t>(expected_str.id_E, element_U32); break;
            }
            check_equal(expected_str.default_F64, value_F64, __LINE__, expected_str.name_pc);
        }
    }
}

static void check_size(rtdb_id_t Id, tU32 ExpectedSize_U32)
{
    rtdb_var_t var = {};
    UNITY_TEST_ASSERT_EQUAL_INT(RTDB_OK, rtdp_getMetadata(Id, var), __LINE__, "Variable is not configured");
    UNITY_TEST_ASSERT_EQUAL_UINT32(ExpectedSize_U32, var.size, __LINE__, "Size does not match the _SIZE constant of rtdb_vars.h");
}

static void test_sizes_of_the_schema_match_the_constants()
{
    check_size(RTDB_CANM_S_RXRELAYINVERTREQ, RTDB_CANM_S_RXRELAYINVERTREQ_SIZE);
    check_size(RTDB_CANM_X_RXACTDIMMVAL, RTDB_CANM_X_RXACTDIMMVAL_SIZE);
    check_size(RTDB_CANM_S_TXGPIOSTATES, RTDB_CANM_S_TXGPIOSTATES_SIZE);
    check_size(RTDB_CANM_S_TXRELAYSTATES, RTDB_CANM_S_TXRELAYSTATES_SIZE);
    check_size(RTDB_DIMH_X_DIMMERTRSHLD, RTDB_DIMH_X_DIMMERTRSHLD_SIZE);
    check_size(RTDB_DIMH_X_DIMMERON, RTDB_DIMH_X_DIMMERON_SIZE);
    check_size(RTDB_DIMH_X_TXDIMMERVAL, RTDB_DIMH_X_TXDIMMERVAL_SIZE);
    check_size(RTDB_DIMH_TI_MS_TXDIMMERTIME, RTDB_DIMH_TI_MS_TXDIMMERTIME_SIZE);
    check_size(RTDB_DIMH_S_TXDIMMERRDYFLAG, RTDB_DIMH_S_TXDIMMERRDYFLAG_SIZE);
    check_size(RTDB_DIOM_TI_US_COOLDOWNPERIOD, RTDB_DIOM_TI_US_COOLDOWNPERIOD_SIZE);
    check_size(RTDB_DIOM_TI_US_TASKTIME, RTDB_DIOM_TI_US_TASKTIME_SIZE);
    check_size(RTDB_DIOM_X_INPUTSTATES, RTDB_DIOM_X_INPUTSTATES_SIZE);
    check_size(RTDB_MBCM_TI_US_TASKPERIODRELAY, RTDB_MBCM_TI_US_TASKPERIODRELAY_SIZE);
    check_size(RTDB_MBCM_TI_US_TASKPERIODPWRMETER, RTDB_MBCM_TI_US_TASKPERIODPWRMETER_SIZE);
    check_size(RTDB_MBCM_X_DESIREDRELAYSTATES, RTDB_MBCM_X_DESIREDRELAYSTATES_SIZE);
    check_size(RTDB_MBCM_X_ACTUALRELAYSTATES, RTDB_MBCM_X_ACTUALRELAYSTATES_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_0, RTDB_MBCM_X_SDM120MREADINGS_0_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_1, RTDB_MBCM_X_SDM120MREADINGS_1_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_2, RTDB_MBCM_X_SDM120MREADINGS_2_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_3, RTDB_MBCM_X_SDM120MREADINGS_3_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_4, RTDB_MBCM_X_SDM120MREADINGS_4_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_5, RTDB_MBCM_X_SDM120MREADINGS_5_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_6, RTDB_MBCM_X_SDM120MREADINGS_6_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_7, RTDB_MBCM_X_SDM120MREADINGS_7_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_8, RTDB_MBCM_X_SDM120MREADINGS_8_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_9, RTDB_MBCM_X_SDM120MREADINGS_9_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_10, RTDB_MBCM_X_SDM120MREADINGS_10_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_11, RTDB_MBCM_X_SDM120MREADINGS_11_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_12, RTDB_MBCM_X_SDM120MREADINGS_12_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_13, RTDB_MBCM_X_SDM120MREADINGS_13_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_14, RTDB_MBCM_X_SDM120MREADINGS_14_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_15, RTDB_MBCM_X_SDM120MREADINGS_15_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_16, RTDB_MBCM_X_SDM120MREADINGS_16_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_17, RTDB_MBCM_X_SDM120MREADINGS_17_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_18, RTDB_MBCM_X_SDM120MREADINGS_18_SIZE);
    check_size(RTDB_MBCM_X_SDM120MREADINGS_19, RTDB_MBCM_X_SDM120MREADINGS_19_SIZE);
}

static void test_schema_can_be_configured_again_after_deinit()
{
    test_rtdp_deinit();
    TEST_ASSERT_FALSE(rtdp_isInit());
    test_rtdp_init();
    TEST_ASSERT_TRUE(rtdp_isInit());
    test_every_id_is_configured();
}

static void test_schema_can_be_configured_a_second_time()
{
    // reconfiguring replaces every variable once, without finding problems
    TEST_ASSERT_EQUAL_UINT32(0, rtdp_configSchema());
}

int main(int argc, char** argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_schema_has_the_expected_number_of_variables);
    RUN_TEST(test_every_id_is_configured);
    RUN_TEST(test_variables_match_the_mapping);
    RUN_TEST(test_power_meter_variables_match_the_mapping);
    RUN_TEST(test_defaults_are_the_initial_values);
    RUN_TEST(test_sizes_of_the_schema_match_the_constants);
    RUN_TEST(test_schema_can_be_configured_again_after_deinit);
    RUN_TEST(test_schema_can_be_configured_a_second_time);
    UNITY_END();
    return 0;
}
