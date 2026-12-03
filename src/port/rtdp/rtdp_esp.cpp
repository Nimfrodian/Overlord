#include "rtdp_esp.h"
#include "rtdp.h"
#include "crcm.h"
#include "tmra.h"
#include "mdll.h"

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#define RTDP_ESP_TI_MS_LOCK_TIMEOUT_U32     ((uint32_t) 50)

static SemaphoreHandle_t rtdp_esp_h_mutex = NULL;

static tB rtdp_esp_lock(void)
{
    return (pdTRUE == xSemaphoreTake(rtdp_esp_h_mutex, pdMS_TO_TICKS(RTDP_ESP_TI_MS_LOCK_TIMEOUT_U32)));
}

static void rtdp_esp_unlock(void)
{
    xSemaphoreGive(rtdp_esp_h_mutex);
}

static tU32 rtdp_esp_ti_ms_readTime(void)
{
    return (tU32) (tmra_ti_us_getCurrentTime_S64() / 1000);
}

void rtdp_esp_init(void)
{
    // the mutex has to exist before anything can access the database
    rtdp_esp_h_mutex = xSemaphoreCreateMutex();
    if (NULL == rtdp_esp_h_mutex)
    {
        errh_reportError(ERRH_ERROR_CRITICAL, MODULE_RTDB, 0, RTDP_API_INIT_U32, ERRID_RTDB_INIT_MUTEX_CREATE);
    }
    else
    {
        tRTDP_INITDATA_STR RtdpCfg =
        {
            .lock_callback = rtdp_esp_lock,
            .unlock_callback = rtdp_esp_unlock,
            .crc_callback = crcm_CRC32_continue,
            .ti_ms_readTime_callback = rtdp_esp_ti_ms_readTime,
        };
        rtdp_init(&RtdpCfg);
    }
}
