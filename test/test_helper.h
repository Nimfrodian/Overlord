#pragma once
#include <unity.h>
#include "errh.h"
#include "rtdp.h"

#define TEST_ti_ms_MAIN_FUNC_CYCLE_TIME_U32 ((tU32) 5)

extern tERRH_ERRORDATA_STR noErrorCode;

typedef struct
{
    tERRH_ERRORTYPE_E level_E;
    tU32 moduleId_U32;
    tU32 instanceId_U32;
    tU32 apiId_U32;
    tU32 errorId_U32;
} tTEST_ERRHREPORT_STR;

void test_errh_setUp(void);
void test_errh_tearDown(void);
tERRH_ERRORDATA_STR test_errh_getLastError(void);
void test_errh_isLastErrorAsExpected(tERRH_ERRORDATA_STR expected);
tU32 test_errh_getReportCount(void);                    ///< errors reported since setUp, up to a limit
tTEST_ERRHREPORT_STR test_errh_getReport(tU32 index);   ///< in the order they were reported
char* errorline(const char* text_form, ...);
tU32 extract_u32_from_bytes(const tU8* data);

// Fake platform for the RTDB platform module. setUp initializes it, tearDown removes the database again.
void test_rtdp_init(void);
void test_rtdp_deinit(void);
void test_rtdp_setLockFails(tB fails);
tU32 test_rtdp_getLockCount(void);          ///< successful and failed attempts to take the mutex
tU32 test_rtdp_getMaxLockDepth(void);       ///< 1 if the mutex was never taken while it was already held
tU32 test_rtdp_getCrcCallCount(void);
void test_rtdp_setTime(tU32 ti_ms);
void test_rtdp_advanceTime(tU32 ti_ms);