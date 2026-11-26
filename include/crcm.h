/*
*   CRC calculation module
*
*
*/

#pragma once
#include "vars.h"

/**
 * @brief CRC16 calculation function
 * @param str message content on which CRC is to be calculated
 * @param usDataLen length of the message (excluding CRC bytes)
 * @return CRC16 value
 */
tU16 crcm_CRC16_Modbus(tU8* str, tU32 usDataLen);

/**
 * @brief CRC32 calculation function
 * @param data_U8 data to be CRC'd
 * @param length_U32 length of the data
 * @return CRC32 value
 */
tU32 crcm_CRC32(const tU8* data_U8, tU32 length_U32);

/**
 * @brief CRC32 calculation that continues an earlier result, so that data can be CRC'd in several parts.
 * The result of the previous call is passed as crc_U32, 0 starts a new CRC. Calling it with 0 is the same as crcm_CRC32.
 * @param crc_U32 CRC of the data so far
 * @param data_U8 data to be added to the CRC
 * @param length_U32 length of the data
 * @return CRC32 value
 */
tU32 crcm_CRC32_continue(tU32 crc_U32, const tU8* data_U8, tU32 length_U32);