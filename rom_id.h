#ifndef ROM_ID_H_
#define ROM_ID_H_

#include <stdint.h>

/**
 * Hardcoded 64-bit ROM ID for this 1-Wire slave device.
 *
 * Format (LSB-first on the wire):
 *   byte 0: family code   (0x28 = DS18B20-compatible)
 *   bytes 1-6: serial number (little-endian: AA-79-97-14-14-02)
 *   byte 7: CRC-8 over bytes 0-6
 *
 * CRC verified: crc8_dallas(28 AA 79 97 14 14 02) = 0xCB
 */

#define ROM_FAMILY    0x28

static const uint8_t ROM_ID[8] = {
    0x28,  // Family code (DS18B20-compatible)
    0xAA,  // Serial [0]
    0x79,  // Serial [1]
    0x97,  // Serial [2]
    0x14,  // Serial [3]
    0x14,  // Serial [4]
    0x02,  // Serial [5]
    0xCB   // CRC-8 (precomputed)
};

#endif // ROM_ID_H_
