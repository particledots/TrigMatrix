// See include/trig/Pattern.h. Ported from Mutable's pattern_generator.cc (Copyright 2011 Emilie Gillet), changed.
// GPL-3.0-or-later.

#include "trig/Pattern.h"

#include <initializer_list>

namespace trig
{
    static int clampInt (int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

    uint8_t drumLevel (int step, int part, int x, int y)
    {
        x = clampInt (x, 0, 255);
        y = clampInt (y, 0, 255);
        const int i = x >> 6, j = y >> 6;
        const int offset = clampInt (part, 0, kParts - 1) * kSteps + (step & (kSteps - 1));
        const uint8_t a = kNodes[kDrumMap[i][j]][offset];
        const uint8_t b = kNodes[kDrumMap[i + 1][j]][offset];
        const uint8_t c = kNodes[kDrumMap[i][j + 1]][offset];
        const uint8_t d = kNodes[kDrumMap[i + 1][j + 1]][offset];
        const uint8_t bx = (uint8_t) (x << 2), by = (uint8_t) (y << 2);
        return mix (mix (a, b, bx), mix (c, d, bx), by);
    }

    Hits drumHits (int step, int x, int y, const int density[kParts], const uint8_t perturbation[kParts])
    {
        Hits h;
        for (int i = 0; i < kParts; ++i)
        {
            uint8_t level = drumLevel (step, i, x, y);
            if (level < 255 - perturbation[i]) level = (uint8_t) (level + perturbation[i]);
            else                               level = 255;
            const uint8_t threshold = (uint8_t) (255 - clampInt (density[i], 0, 255));
            if (level > threshold)
            {
                if (level > 192) h.accent = (uint8_t) (h.accent | (1 << i));
                h.hit = (uint8_t) (h.hit | (1 << i));
            }
        }
        return h;
    }

    uint32_t euclideanPattern (int length, int density)
    {
        length = clampInt (length, 1, 32);
        return kEuclid[(length - 1) * 32 + (clampInt (density, 0, 255) >> 3)];
    }

    Hits euclideanHits (long long sixteenth, const int length[kParts], const int density[kParts])
    {
        Hits h;
        for (int i = 0; i < kParts; ++i)
        {
            const int len = clampInt (length[i], 1, 32);
            const int at = floorMod (sixteenth, len);
            if (euclideanPattern (len, density[i]) & (1u << at)) h.hit = (uint8_t) (h.hit | (1 << i));
            if (at == 0) h.accent = (uint8_t) (h.accent | (1 << i));
        }
        return h;
    }

    uint8_t randomByte (int seed, long long pattern, int pass, int part)
    {
        // splitmix64 over the four numbers
        uint64_t z = (uint64_t) (uint32_t) seed * 0x9E3779B97F4A7C15ull;
        for (const uint64_t v : { (uint64_t) pattern, (uint64_t) (uint32_t) pass, (uint64_t) (uint32_t) part })
        {
            z += v + 0x9E3779B97F4A7C15ull;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            z ^= z >> 31;
        }
        return (uint8_t) (z >> 56);
    }

    double stepTime (long long step, int amount)
    {
        const long long pair = floorDiv (step, 4);            // two 1/16 notes = half a quarter note
        const int j = floorMod (step, 4);
        const double s = (double) amount / 128.0;
        const double in = j < 2 ? j * 0.125 * (1.0 + s) : 0.25 * (1.0 + s) + (j - 2) * 0.125 * (1.0 - s);
        return (double) pair * 0.5 + in;
    }
} // namespace trig
