// TrigMatrix pattern generator: which of the three parts hit on a step, and which are accented. No state.
//
// Ported from pattern_generator.cc of github.com/pichenettes/eurorack, folder grids (Copyright 2011 Emilie Gillet),
// and changed: rewritten as portable C++ functions that are given the step number instead of counting it, so the
// plugin can lock to the host's song position. GPL-3.0-or-later (see LICENSE). check: engine/tests/firmware_test.cpp
// runs the unchanged firmware file next to these functions.

#pragma once

#include <cstdint>

namespace trig
{
    inline constexpr int kParts = 3;          // bass drum, snare, hi-hat
    inline constexpr int kSteps = 32;         // steps in a drum pattern: 1/32 notes, so 4 quarter notes

    extern const uint8_t kNodes[25][kParts * kSteps];
    extern const uint8_t kDrumMap[5][5];
    extern const uint32_t kEuclid[1024];

    struct Hits
    {
        uint8_t hit = 0;      // bit i: part i plays
        uint8_t accent = 0;   // bit i: the module's accent output i. Drums: a strong hit. Euclidean: first step of the cycle.
    };

    inline uint8_t mulShift8 (uint8_t a, uint8_t b) { return (uint8_t) ((a * b) >> 8); }
    inline uint8_t mix (uint8_t a, uint8_t b, uint8_t balance) { return (uint8_t) ((a * (255 - balance) + b * balance) >> 8); }

    // The stored level (0..255) of a part on a step at map position x, y (0..255 each), blended from the four nodes around it.
    uint8_t drumLevel (int step, int part, int x, int y);

    // density 0..255 per part; perturbation is the random lift of each part for the current pattern.
    Hits drumHits (int step, int x, int y, const int density[kParts], const uint8_t perturbation[kParts]);

    // The cycle of one part as bits: length 1..32, density 0..255 (32 positions, as the module).
    uint32_t euclideanPattern (int length, int density);

    // sixteenth: how many 1/16 notes since the start of the song (may be negative during a count-in).
    Hits euclideanHits (long long sixteenth, const int length[kParts], const int density[kParts]);

    // The random lift: the module draws one random byte per part at the first step of each pattern. Here the byte comes
    // from the seed, the pattern's number in the song and the cycle pass, so it can always be worked out again.
    uint8_t randomByte (int seed, long long pattern, int pass, int part);
    inline uint8_t perturbationFrom (uint8_t byte, int randomness) { return mulShift8 (byte, (uint8_t) (randomness >> 2)); }

    // Swing. percent 0..100 maps to the module's own range 0..42 (out of 128).
    inline int swingAmount (int percent) { return (percent * 42 + 50) / 100; }
    // When 1/32 step n starts, in quarter notes from the start of the song. Pairs of 1/16 notes: the first is longer by
    // amount/128, the second shorter by the same.
    double stepTime (long long step, int amount);

    inline long long floorDiv (long long a, long long b) { const long long q = a / b; return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q; }
    inline int floorMod (long long a, long long b) { return (int) (a - floorDiv (a, b) * b); }
} // namespace trig
