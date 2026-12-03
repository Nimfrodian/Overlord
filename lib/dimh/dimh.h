
/*
*
* Dimmer handler
* Controls dimmer based on GPIO and CAN inputs
*
*/

#pragma once

#include "vars.h"

#define DIMH_API_INIT_U32                  ((uint32_t) 1)
#define DIMH_API_NVSM_RUN_U32              ((uint32_t) 2)

// Stable diagnostic IDs; never reuse an assigned value.
#define ERRID_DIMH_INIT_ERRH_MODULE_ALREADY_INIT 1 // DIMH_API_INIT_U32 ERRH_MODULE_ALREADY_INIT
#define ERRID_DIMH_INIT_ERRH_POINTER_IS_NULL     2 // DIMH_API_INIT_U32 ERRH_POINTER_IS_NULL

#define DIMH_NUM_OF_DIMMERS_U32            ((uint32_t) 32)   ///< number of dimmer channels, one for each GPIO input

typedef struct
{
} tDIMH_INITDATA_STR;

void dimh_init(tDIMH_INITDATA_STR* dimhCfg);

/// Returns the module to its uninitialized state
void dimh_deinit(void);
void dimh_run_5ms(void);