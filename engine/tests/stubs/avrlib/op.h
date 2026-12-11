// Stand-in for the firmware's chip arithmetic: the portable versions of the same operations (avrlib, op.h).
#pragma once
#include "avrlib/base.h"
namespace avrlib
{
    static inline uint8_t U8Mix (uint8_t a, uint8_t b, uint8_t balance) { return (uint8_t) ((a * (255 - balance) + b * balance) >> 8); }
    static inline uint8_t U8U8MulShift8 (uint8_t a, uint8_t b) { return (uint8_t) ((a * b) >> 8); }
    static inline uint16_t U8U8Mul (uint8_t a, uint8_t b) { return (uint16_t) (a * b); }
}
