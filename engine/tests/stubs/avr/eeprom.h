// Stand-in: the module's saved settings (drum mode, 24 ppqn).
#pragma once
#include <stdint.h>
static inline uint8_t eeprom_read_byte (const uint8_t*) { return 0x40 | 0x08 | 2; }
static inline void eeprom_write_byte (uint8_t*, uint8_t) {}
