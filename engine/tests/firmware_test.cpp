// The module's own firmware, run next to the engine.
//
// firmware/grids/ holds the UNCHANGED files pattern_generator.cc, pattern_generator.h, resources.cc, resources.h and
// hardware_config.h of github.com/pichenettes/eurorack (Copyright Emilie Gillet, GPL-3.0-or-later), compiled here with
// stand-ins for the chip (stubs/). Both get the same knob positions and the same random bytes.
//
// What is deliberately different in the plugin, and so not compared here: the step comes from the host's song position
// (the module counts clock pulses), and Swing is a control of its own (on the module it takes the Randomness knob).

#include <cstdio>
#include <cstring>
#include <functional>
#include <algorithm>
#include <map>
#include <random>
#include <set>
#include <string.h>
#include <tuple>
#include <vector>

#include "avrlib/base.h"
#define private public          // the test reads the firmware's map lookup directly
#include "grids/pattern_generator.h"
#undef private
#include "grids/resources.h"

#include "trig/Engine.h"

static long long checks = 0, failures = 0;
#define CHECK(cond, ...)                                              \
    do { ++checks; if (! (cond)) { ++failures; if (failures < 20) {   \
        std::printf ("FAIL line %d: %s  ", __LINE__, #cond);          \
        std::printf (__VA_ARGS__); std::printf ("\n"); } } } while (0)

// ---- the random bytes the firmware receives
static std::function<uint8_t()> randomSource;
namespace avrlib { uint8_t testRandomByte() { return randomSource ? randomSource() : 0; } }

using grids::PatternGenerator;
using grids::pattern_generator;

// One tick of the firmware's clock; returns its outputs (bits 0-2 triggers, 3-5 accents or common/clock/reset).
static uint8_t tick (int pulses)
{
    pattern_generator.TickClock ((uint8_t) pulses);
    return pattern_generator.state() & 0x3f;
}

static void setDrums (int x, int y, int randomness, const int density[3])
{
    auto* s = pattern_generator.mutable_settings();
    s->options.drums.x = (uint8_t) x;
    s->options.drums.y = (uint8_t) y;
    s->options.drums.randomness = (uint8_t) randomness;
    for (int i = 0; i < 3; ++i) s->density[i] = (uint8_t) density[i];
}

static void setEuclid (const int length[3], const int density[3])
{
    auto* s = pattern_generator.mutable_settings();
    for (int i = 0; i < 3; ++i)
    {
        s->options.euclidean_length[i] = (uint8_t) ((length[i] - 1) << 3);
        s->density[i] = (uint8_t) density[i];
    }
}

static void testTables()
{
    for (int n = 0; n < 25; ++n)
        for (int i = 0; i < 96; ++i) CHECK (trig::kNodes[n][i] == grids::node_table[n][i], "node %d byte %d", n, i);
    for (int i = 0; i < 1024; ++i) CHECK (trig::kEuclid[i] == grids::lut_res_euclidean[i], "euclidean %d", i);
}

static void testMap()
{
    for (int x = 0; x < 256; ++x)
        for (int y = 0; y < 256; ++y)
            for (int part = 0; part < 3; ++part)
                for (int step = 0; step < 32; ++step)
                    CHECK (trig::drumLevel (step, part, x, y) == PatternGenerator::ReadDrumMap ((uint8_t) step, (uint8_t) part, (uint8_t) x, (uint8_t) y),
                           "x %d y %d part %d step %d", x, y, part, step);
    std::printf ("  map: every X/Y position, part and step compared\n");
}

// One whole pattern through the firmware's own clock against drumHits(), with the same random bytes.
static void compareBar (int x, int y, int randomness, const int density[3], const uint8_t bytes[3], bool common)
{
    setDrums (x, y, randomness, density);
    pattern_generator.set_output_clock (common);
    int at = 0;
    randomSource = [&] { return bytes[at++ % 3]; };
    pattern_generator.Reset();
    uint8_t lift[3];
    for (int i = 0; i < 3; ++i) lift[i] = trig::perturbationFrom (bytes[i], randomness);
    for (int step = 0; step < 32; ++step)
    {
        const uint8_t state = tick (3);                     // 8 ppqn: one step a tick
        const trig::Hits h = trig::drumHits (step, x, y, density, lift);
        CHECK ((state & 7) == h.hit, "hits: x %d y %d rnd %d step %d: firmware %d engine %d", x, y, randomness, step, state & 7, h.hit);
        if (common)
            CHECK (((state & 8) != 0) == (h.accent != 0), "common accent: x %d y %d step %d", x, y, step);
        else
            CHECK ((state >> 3) == h.accent, "accents: x %d y %d step %d: firmware %d engine %d", x, y, step, state >> 3, h.accent);
    }
}

static void testDrums()
{
    pattern_generator.set_output_mode (grids::OUTPUT_MODE_DRUMS);
    const uint8_t none[3] = { 0, 0, 0 };
    for (int d = 0; d < 256; ++d)                            // every density value
    {
        const int density[3] = { d, d, d };
        for (int x = 0; x < 256; x += 51)
            for (int y = 0; y < 256; y += 51) compareBar (x, y, 0, density, none, false);
    }
    std::mt19937 rng (7);
    for (int n = 0; n < 60000; ++n)                          // random settings and random bytes
    {
        const int density[3] = { (int) (rng() % 256), (int) (rng() % 256), (int) (rng() % 256) };
        const uint8_t bytes[3] = { (uint8_t) rng(), (uint8_t) rng(), (uint8_t) rng() };
        compareBar ((int) (rng() % 256), (int) (rng() % 256), (int) (rng() % 256), density, bytes, (n & 1) != 0);
    }
    std::printf ("  drums: every density value, random settings and randomness compared\n");
}

static void testEuclidean()
{
    pattern_generator.set_output_mode (grids::OUTPUT_MODE_EUCLIDEAN);
    pattern_generator.set_output_clock (false);
    for (int len = 1; len <= 32; ++len)
        for (int d = 0; d < 256; ++d)
        {
            const int length[3] = { len, 33 - len, 1 + (len * 7) % 32 };
            const int density[3] = { d, 255 - d, (d * 3) % 256 };
            setEuclid (length, density);
            pattern_generator.Reset();
            for (int step = 0; step < 160; ++step)
            {
                const uint8_t state = tick (3);
                if (step & 1) { CHECK (state == 0, "euclidean odd step %d fired", step); continue; }
                const trig::Hits h = trig::euclideanHits (step / 2, length, density);
                CHECK ((state & 7) == h.hit && (state >> 3) == h.accent, "euclidean len %d d %d step %d: firmware %d engine %d/%d",
                       len, d, step, state, h.hit, h.accent);
            }
        }
    std::printf ("  euclidean: every length and every density value compared\n");
}

// The whole engine (song position in, notes out) against the firmware's own clock, step by step, at all three
// clock resolutions, with the firmware fed the engine's random bytes.
struct Note { long long step; int pitch, velocity; };
static bool operator< (const Note& a, const Note& b) { return std::tie (a.step, a.pitch, a.velocity) < std::tie (b.step, b.pitch, b.velocity); }

static void testWholeEngine()
{
    struct Collect final : trig::Sink
    {
        std::multiset<Note> notes;
        long long blockStart = 0;
        void note (int offset, bool on, int, int pitch, int velocity) override
        {
            // 120 bpm at 48 kHz: a 1/32 step is 3000 samples
            if (on) notes.insert ({ (blockStart + offset + 1500) / 3000, pitch, velocity });
        }
    };
    std::mt19937 rng (99);
    for (int run = 0; run < 1200; ++run)
    {
        trig::Settings s;
        s.mode = run % 2;
        s.x = (int) (rng() % 256); s.y = (int) (rng() % 256);
        s.randomness = run % 3 ? (int) (rng() % 256) : 0;
        for (int i = 0; i < 3; ++i) { s.density[i] = (int) (rng() % 256); s.length[i] = 1 + (int) (rng() % 32); }
        s.resolution = (int) (rng() % 3);
        s.seed = 1 + (int) (rng() % 9999);
        s.accents = (int) (rng() % 2);

        trig::Engine engine;
        Collect got;
        const long long total = 4 * 32 * 3000;              // four patterns
        for (long long pos = 0; pos < total;)
        {
            const int n = (int) std::min<long long> (total - pos, 1 + (long long) (rng() % 4000));
            trig::Block b;
            b.playing = b.havePosition = true;
            b.sampleRate = 48000.0; b.bpm = 120.0; b.numSamples = n;
            b.ppq = (double) pos / 24000.0;
            got.blockStart = pos;
            engine.process (s, b, got);
            pos += n;
        }

        pattern_generator.set_output_mode (s.mode == trig::kModeEuclidean ? grids::OUTPUT_MODE_EUCLIDEAN : grids::OUTPUT_MODE_DRUMS);
        pattern_generator.set_output_clock (s.accents == trig::kAccentsCommon);
        if (s.mode == trig::kModeDrums) setDrums (s.x, s.y, s.randomness, s.density);
        else                          setEuclid (s.length, s.density);
        const int pulses = s.resolution == trig::kRes4 ? 6 : s.resolution == trig::kRes8 ? 3 : 1;
        long long bar = 0; int part = 0;
        randomSource = [&] { const uint8_t v = trig::randomByte (s.seed, bar, 0, part); part = (part + 1) % 3; return v; };
        pattern_generator.Reset();
        std::multiset<Note> want;
        for (int p = 0; p < 4 * 96; p += pulses)            // 24 ppqn pulses; 3 per step
        {
            const long long step = p / 3;
            bar = step / 32;
            const uint8_t state = tick (pulses);
            const int hit = state & 7;
            for (int i = 0; i < 3; ++i)
                if (hit & (1 << i))
                {
                    const bool accent = s.accents == trig::kAccentsCommon ? (state & 8) != 0 : (state & (8 << i)) != 0;
                    want.insert ({ step, s.note[i], accent ? s.accentVelocity : s.velocity });
                }
        }
        auto same = [] (const std::multiset<Note>& a, const std::multiset<Note>& b)
        {
            if (a.size() != b.size()) return false;
            return std::equal (a.begin(), a.end(), b.begin(), [] (const Note& x, const Note& y) { return ! (x < y) && ! (y < x); });
        };
        CHECK (same (got.notes, want), "run %d mode %d res %d rnd %d: engine %zu notes, firmware %zu", run, s.mode, s.resolution, s.randomness,
               got.notes.size(), want.size());
    }
    std::printf ("  whole engine against the firmware's clock: 1,200 runs of four patterns\n");
}

static void testSwing()
{
    // the module's swing amount is its Randomness knob (0..255) * 43 / 256, so 0..42; ours spans the same range
    int most = 0;
    pattern_generator.set_swing (1);
    pattern_generator.set_output_mode (grids::OUTPUT_MODE_DRUMS);
    for (int r = 0; r < 256; ++r)
    {
        const int density[3] = { 0, 0, 0 };
        setDrums (0, 0, r, density);
        pattern_generator.Reset();
        most = std::max (most, (int) pattern_generator.swing_amount());
    }
    CHECK (most == trig::swingAmount (100), "largest swing: firmware %d, engine %d", most, trig::swingAmount (100));
    CHECK (trig::swingAmount (0) == 0, "no swing at 0");
    // long on the first 1/16 of each pair, short on the second, as the module
    setDrums (0, 0, 255, std::vector<int> (3, 0).data());
    pattern_generator.Reset();
    for (int step = 0; step < 64; ++step)
    {
        const int amount = pattern_generator.swing_amount();
        const double length = trig::stepTime (step + 1, 42) - trig::stepTime (step, 42);
        CHECK ((amount > 0) == (length > 0.125), "swing direction at step %d: module %d, ours %.4f", step, amount, length);
        tick (3);
    }
    pattern_generator.set_swing (0);
}

int main()
{
    pattern_generator.Init();
    pattern_generator.set_swing (0);
    pattern_generator.set_gate_mode (false);
    testTables();
    testMap();
    testDrums();
    testEuclidean();
    testWholeEngine();
    testSwing();
    std::printf ("firmware tests: %lld checks, %lld failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
