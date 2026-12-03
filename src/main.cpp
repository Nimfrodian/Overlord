#include "main.h"
#include "rtos_delay.h"
#include "stled.h"

// Firmware version 2.xx.yy

static void main_updateStatusLeds(tB Starting_tB)
{
    tSTLED_OUTPUTS_STR outputs_str = stled_getOutputs(
        Starting_tB, errh_readLatchedSeverity(), (uint64_t) tmra_ti_us_getCurrentTime_S64());

    pina_setGpioLevel(PINA_LED_STATUS_GREEN, outputs_str.green_tB);
    pina_setGpioLevel(PINA_LED_STATUS_YELLOW, outputs_str.yellow_tB);
    pina_setGpioLevel(PINA_LED_STATUS_RED, outputs_str.red_tB);
}

extern "C" void app_main(void)
{
    pina_setGpioAsOutput(PINA_LED_STATUS_GREEN);
    pina_setGpioAsOutput(PINA_LED_STATUS_YELLOW);
    pina_setGpioAsOutput(PINA_LED_STATUS_RED);
    main_updateStatusLeds(true);

    {
        tTMRA_INITDATA_STR TmraCfg =
        {};
        tmra_init(&TmraCfg);
        main_updateStatusLeds(true);

        tTIMH_INITDATA_STR timh_cfgData_str =
        {
            .timh_ti_us_sysTimeFunc_pfS64 = &tmra_ti_us_getCurrentTime_S64,
        };
        timh_init(&timh_cfgData_str);
        main_updateStatusLeds(true);

        tERRH_INITDATA_STR ErrhCfg =
        {
            .ti_us_readSystemTimeCallback_S64 = tmra_ti_us_getCurrentTime_S64,
            .ti_readCurrentGlobalTimeCallback_S64 = timh_ti_readCurrentGlobalTime,
            .reportErrorCallback = ERRH_INTERNAL_CALLBACK,
        };
        errh_init(&ErrhCfg);
        main_updateStatusLeds(true);

        tSERA_INITDATA_STR SeraCfg =
        {};
        sera_init(&SeraCfg);
        main_updateStatusLeds(true);
        sera_print("SERA module initialized\n");

        tNVSM_INITDATA_STR NvsmCfg =
        {
            .ti_ms_taskDelay_U32 = MAIN_TI_ms_TASK_DELAY_U32, // executed in main task
        };
        nvsm_init(&NvsmCfg);
        main_updateStatusLeds(true);
        sera_print("NVSM module initialized\n");

        tCANP_INITDATA_STR CanpCfg =
        {
            .ti_ms_taskDelay_U32 = MAIN_TI_ms_TASK_DELAY_U32, // executed in main task
        };
        canp_init(&CanpCfg);
        main_updateStatusLeds(true);

        rtdp_esp_init();
        main_updateStatusLeds(true);
        sera_print("RTDB module initialized\n");

        tDMAS_INITDATA_STR DmasCfg =
        {};
        dmas_init(&DmasCfg);
        main_updateStatusLeds(true);
        sera_print("DMAS module initialized\n");

        tDIOM_INITDATA_STR DiomCfg =
        {};
        diom_init(&DiomCfg);
        main_updateStatusLeds(true);
        sera_print("DIOM module initialized\n");

        tMBCM_INITDATA_STR MbcmCfg =
        {};
        mbcm_init(&MbcmCfg);
        main_updateStatusLeds(true);
        sera_print("MBCM module initialized\n");

        tDIMH_INITDATA_STR DimhCfg =
        {};
        dimh_init(&DimhCfg);
        main_updateStatusLeds(true);
        sera_print("DIMH module initialized\n");

        sera_print("Initialization time: %lli us\n", timh_ti_us_readSystemTime_S64());
    }

    main_updateStatusLeds(false);

    // Main loop
    while(1)
    {
        main_updateStatusLeds(false);
        //rework from here
        {
            tCANM_X_CANMSGDATA_STR* rxDataPtr = canm_pstr_readCanMsgData(CAN_DMAS_COMMAND_MESSAGE);
            if (1 == rxDataPtr->canRdyForParse_tB)
            {
                dmas_canMsgParse_ev( rxDataPtr->canMsg_str.data, &rxDataPtr->canMsg_str.identifier);
                canm_x_clearFlagForCanMsgParse(CAN_DMAS_COMMAND_MESSAGE);
            }
        }

        {
            for (tU8 dmasMsgIndx = CAN_DMAS_SEND_MESSAGE0; dmasMsgIndx <= CAN_DMAS_SEND_MESSAGE15; dmasMsgIndx++)
            {
                tDMAS_MESSAGEDATA_STR preparedData = dmas_getReadyData();
                if (true == preparedData.isReady_U8)
                {
                    tCANM_X_CANMSGDATA_STR* msgPtr_pstr = canm_pstr_readCanMsgData((tCANM_CANMSGINDX_E) dmasMsgIndx);
                    msgPtr_pstr->canMsg_str.data[0] = preparedData.payload_U8[0];
                    msgPtr_pstr->canMsg_str.data[1] = preparedData.payload_U8[1];
                    msgPtr_pstr->canMsg_str.data[2] = preparedData.payload_U8[2];
                    msgPtr_pstr->canMsg_str.data[3] = preparedData.payload_U8[3];
                    msgPtr_pstr->canMsg_str.data[4] = preparedData.payload_U8[4];
                    msgPtr_pstr->canMsg_str.data[5] = preparedData.payload_U8[5];
                    msgPtr_pstr->canMsg_str.data[6] = preparedData.payload_U8[6];
                    msgPtr_pstr->canMsg_str.data[7] = preparedData.payload_U8[7];

                    msgPtr_pstr->canMsg_str.identifier = preparedData.identifier_U32;
                    msgPtr_pstr->canRdyForTx_tB = true;
                }
                else
                {
                    break;
                }
            }
        }

        canm_transceive_run_5ms();

        rtdp_run_5ms();

        dmas_run_5ms();

        nvsm_run_5ms();

        dimh_run_5ms();

        RTOS_DELAY_MS(MAIN_TI_ms_TASK_DELAY_U32);
    }
}