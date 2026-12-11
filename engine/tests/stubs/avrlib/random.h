// Stand-in for the firmware's random generator: the test decides which bytes the firmware gets.
#pragma once
#include "avrlib/base.h"
namespace avrlib
{
    uint8_t testRandomByte();
    class Random
    {
    public:
        static void Update() {}
        static uint16_t state() { return 0; }
        static uint8_t GetByte() { return testRandomByte(); }
    };
}
