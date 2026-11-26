/*
*   ESP32 platform glue for the RTDB platform module (lib/rtdp)
*   Provides the mutex, the hardware CRC and the time source
*/

#pragma once

/**
 * @brief Creates the RTDB mutex and initializes the RTDB platform module with the ESP32 callbacks.
 * Reports a critical error and leaves the database unusable if the mutex cannot be created.
 * @param void
 * @return (void)
 */
void rtdp_esp_init(void);
