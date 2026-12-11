// Engine tests: timing, the host's transport (stop, jump, cycle, tempo), repeatability, no stuck notes, processor time.
// The pattern logic itself is compared with the module's firmware in firmware_test.cpp.

#include "trig/Engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <string>
#include <vector>

static long long checks = 0, failures = 0;
#define CHECK(cond, ...)                                                          \
    do { ++checks; if (! (cond)) { ++failures; if (failures < 25) {               \
        std::printf ("::error title=engine test::line %d: %s  ", __LINE__, #cond); \
        std::printf (__VA_ARGS__); std::printf ("\n"); } } } while (0)

struct Event
{
    long long sample = 0;
    double ppq = 0.0;       // song position of the event
    bool on = false;
    int channel = 0, pitch = 0, velocity = 0;
};

// A pretend host: plays the engine block by block and keeps every note event.
struct Host final : trig::Sink
{
    trig::Engine engine;
    trig::Settings s;
    double rate = 48000.0, bpm = 120.0, ppq = 0.0, loopStart = 0.0, loopEnd = 0.0;
    bool playing = true, looping = false, splitsAtCycle = false;
    long long clock = 0;                    // samples since the test began
    std::vector<Event> events, block;
    std::map<int, int> held;                // channel * 128 + pitch -> notes sounding
    int blockSamples = 0;
    double blockPpq = 0.0;

    void note (int offset, bool on, int channel, int pitch, int velocity) override
    {
        CHECK (offset >= 0 && offset < std::max (1, blockSamples), "offset %d in a block of %d", offset, blockSamples);
        block.push_back ({ clock + offset, blockPpq + offset * bpm / 60.0 / rate, on, channel, pitch, velocity });
    }

    // Sorts the block's events as a MIDI buffer does (by position, otherwise in the order given) and follows each note.
    void settle()
    {
        std::stable_sort (block.begin(), block.end(), [] (const Event& a, const Event& b) { return a.sample < b.sample; });
        for (const auto& e : block)
        {
            int& n = held[e.channel * 128 + e.pitch];
            if (e.on) { CHECK (n == 0, "note %d struck while sounding", e.pitch); ++n; }
            else      { CHECK (n == 1, "note %d ended while silent", e.pitch); --n; }
            events.push_back (e);
        }
        block.clear();
    }

    trig::Block makeBlock (int n) const
    {
        trig::Block b;
        b.playing = playing; b.havePosition = true; b.looping = looping;
        b.ppq = ppq; b.bpm = bpm; b.sampleRate = rate; b.loopStart = loopStart; b.loopEnd = loopEnd;
        b.numSamples = n;
        return b;
    }

    void run (int n)
    {
        const double qps = bpm / 60.0 / rate;
        if (looping && playing && splitsAtCycle && ppq < loopEnd && ppq + n * qps > loopEnd + 1.0e-9)
        {
            const int first = (int) std::ceil ((loopEnd - ppq) / qps - 1.0e-6);     // the host cuts the block at the cycle end
            if (first > 0 && first < n) { runOne (first); ppq = loopStart; runOne (n - first); return; }
        }
        runOne (n);
    }

    void runOne (int n)
    {
        blockSamples = n;
        blockPpq = ppq;
        engine.process (s, makeBlock (n), *this);
        settle();
        clock += n;
        if (playing)
        {
            ppq += n * bpm / 60.0 / rate;
            if (looping && loopEnd > loopStart && ppq >= loopEnd - 1.0e-9 && ppq - n * bpm / 60.0 / rate < loopEnd)
                ppq = loopStart + std::max (0.0, ppq - loopEnd);
        }
    }

    void play (long long samples, int blockSize)
    {
        while (samples > 0)
        {
            const int n = (int) std::min<long long> (samples, blockSize);
            run (n);
            samples -= n;
        }
    }

    int sounding() const { int n = 0; for (const auto& h : held) n += h.second; return n; }
    std::vector<Event> ons() const
    {
        std::vector<Event> v;
        for (const auto& e : events) if (e.on) v.push_back (e);
        return v;
    }
};

// A note-on list as text, by song position rounded to 1/96 of a quarter, for comparing two runs.
static std::string pattern (const std::vector<Event>& ons, double from, double to)
{
    std::vector<std::string> lines;
    for (const auto& e : ons)
        if (e.ppq >= from - 0.01 && e.ppq < to - 0.01)
            lines.push_back (std::to_string (std::llround ((e.ppq - from) * 96.0)) + ":" + std::to_string (e.pitch) + "/" + std::to_string (e.velocity));
    std::sort (lines.begin(), lines.end(), [] (const std::string& a, const std::string& b)
               { return std::stol (a) != std::stol (b) ? std::stol (a) < std::stol (b) : a < b; });
    std::string out;
    for (const auto& l : lines) out += l + " ";
    return out;
}

static const long long kBar = 96000;        // samples in a bar of 4/4 at 120 bpm, 48 kHz

static void testBasics()
{
    Host h;                                                          // the defaults
    h.play (kBar, 512);
    const auto ons = h.ons();
    CHECK (ons.size() >= 12, "the defaults give a pattern: %zu notes in the first bar", ons.size());
    int kicks = 0, snares = 0, hats = 0;
    bool kickOnOne = false;
    for (const auto& e : ons)
    {
        CHECK (e.sample % 3000 == 0, "a note off the 1/32 grid at sample %lld", e.sample);
        CHECK (e.channel == 9, "channel %d", e.channel);
        CHECK (e.velocity == 90 || e.velocity == 120, "velocity %d", e.velocity);
        kicks += e.pitch == 36; snares += e.pitch == 38; hats += e.pitch == 42;
        kickOnOne |= e.pitch == 36 && e.sample == 0;
    }
    CHECK (kicks > 0 && snares > 0 && hats > 0 && kickOnOne, "kick %d snare %d hat %d, kick on beat one %d", kicks, snares, hats, (int) kickOnOne);

    // every note-off half a step after its note-on
    for (size_t i = 0; i < h.events.size(); ++i)
        if (h.events[i].on)
        {
            size_t j = i + 1;
            while (j < h.events.size() && (h.events[j].on || h.events[j].pitch != h.events[i].pitch)) ++j;
            if (j < h.events.size())
                CHECK (std::llabs (h.events[j].sample - h.events[i].sample - 1500) <= 1, "note length %lld", h.events[j].sample - h.events[i].sample);
        }

    // two parts on one note: one strike, the louder velocity
    Host one;
    one.s.note[1] = one.s.note[2] = 36;
    one.play (kBar, 512);
    for (const auto& e : one.ons()) CHECK (e.pitch == 36, "pitch %d", e.pitch);
    CHECK (one.ons().size() < ons.size(), "shared steps merge: %zu < %zu", one.ons().size(), ons.size());

    // Common accents lift every hit on an accented step
    Host common;
    common.s.accents = trig::kAccentsCommon;
    common.play (kBar, 512);
    std::map<long long, int> velocities;
    for (const auto& e : common.ons())
    {
        auto it = velocities.find (e.sample);
        if (it == velocities.end()) velocities[e.sample] = e.velocity;
        else CHECK (it->second == e.velocity, "common accent: two velocities at sample %lld", e.sample);
    }

    // 4 pulses per quarter: 1/16 steps only
    Host four;
    four.s.resolution = trig::kRes4;
    for (int i = 0; i < 3; ++i) four.s.density[i] = 255;
    four.play (kBar, 777);
    for (const auto& e : four.ons()) CHECK (e.sample % 6000 == 0, "resolution 4: note at %lld", e.sample);
    CHECK (four.ons().size() > 16, "resolution 4 still plays");

    // Density 0 is silent
    Host none;
    for (int i = 0; i < 3; ++i) none.s.density[i] = 0;
    none.play (kBar, 512);
    CHECK (none.events.empty(), "density 0: %zu events", none.events.size());
}

static void testSwing()
{
    Host h;
    h.s.swing = 100;
    for (int i = 0; i < 3; ++i) h.s.density[i] = 255;
    h.play (kBar, 256);
    // pairs of 1/16: the second starts at 12000 * 170/256 = 7969 samples instead of 6000
    bool late = false, straightOne = false;
    for (const auto& e : h.ons())
    {
        const long long inPair = e.sample % 12000;
        CHECK (inPair != 6000, "an unswung off-beat at %lld", e.sample);
        late |= std::llabs (inPair - 7969) <= 1;
        straightOne |= inPair == 0;
    }
    CHECK (late && straightOne, "swung 1/16 %d, downbeat %d", (int) late, (int) straightOne);
    CHECK (std::fabs (trig::stepTime (2, 42) - 0.125 * 2 * (1.0 + 42.0 / 128.0)) < 1.0e-12, "step time");
    for (long long n = -200; n < 200; ++n) CHECK (trig::stepTime (n + 1, 42) > trig::stepTime (n, 42), "steps in order at %lld", n);
}

// The same song position gives the same notes, whatever the block size and sample rate: same notes, same order,
// each within a sample or so of the same place.
static std::vector<Event> sorted (std::vector<Event> v)
{
    std::stable_sort (v.begin(), v.end(), [] (const Event& a, const Event& b)
                      { return a.pitch != b.pitch ? a.pitch < b.pitch : a.ppq < b.ppq; });
    return v;
}

static void testBlocks()
{
    std::mt19937 rng (3);
    for (int variant = 0; variant < 6; ++variant)
    {
        trig::Settings s;
        s.mode = variant % 2;
        s.randomness = 180;
        s.swing = variant * 20;
        s.resolution = variant % 3;
        s.density[0] = 200; s.density[1] = 150; s.density[2] = 220;
        std::vector<Event> want;
        for (const double rate : { 48000.0, 44100.0, 96000.0 })
            for (const int size : { 1, 7, 64, 441, 512, 4096, 8192, 0 })
            {
                Host h;
                h.s = s;
                h.rate = rate;
                long long left = (long long) std::llround (rate * 4.0) - 400;      // two bars, less the last moment
                while (left > 0)
                {
                    const int n = (int) std::min<long long> (left, size != 0 ? size : 1 + (long long) (rng() % 3000));
                    h.run (n);
                    left -= n;
                }
                const auto got = sorted (h.ons());
                if (want.empty()) want = got;
                bool same = got.size() == want.size();
                for (size_t i = 0; same && i < got.size(); ++i)
                    same = got[i].pitch == want[i].pitch && got[i].velocity == want[i].velocity && std::fabs (got[i].ppq - want[i].ppq) < 0.0002;
                CHECK (same, "variant %d rate %.0f block %d differs (%zu notes, want %zu)", variant, rate, size, got.size(), want.size());
            }
        CHECK (! want.empty(), "variant %d is silent", variant);
    }
}

static void testRandomness()
{
    auto bars = [] (int seed, int cycle, int count)
    {
        Host h;
        h.s.randomness = 255; h.s.seed = seed; h.s.cycle = cycle;
        h.looping = true; h.loopStart = 0.0; h.loopEnd = 4.0;
        std::vector<std::string> out;
        for (int i = 0; i < count; ++i)
        {
            const size_t first = h.events.size();
            h.play (kBar, 500);
            std::vector<Event> ons;
            for (size_t k = first; k < h.events.size(); ++k) if (h.events[k].on) ons.push_back (h.events[k]);
            out.push_back (pattern (ons, 0.0, 4.0));
        }
        return out;
    };
    const auto evolve = bars (1, trig::kCycleEvolve, 6), again = bars (1, trig::kCycleEvolve, 6);
    const auto repeat = bars (1, trig::kCycleRepeat, 6), other = bars (2, trig::kCycleEvolve, 6);
    CHECK (evolve == again, "the same seed gives the same six passes");
    CHECK (evolve != other, "another seed gives other drums");
    for (int i = 1; i < 6; ++i) CHECK (repeat[i] == repeat[0], "Repeat: pass %d differs", i);
    CHECK (repeat[0] == evolve[0], "the first pass is the same either way");
    int different = 0;
    for (int i = 1; i < 6; ++i) different += evolve[i] != evolve[0];
    CHECK (different > 0, "Evolve changes from pass to pass");

    // Randomness 0: the seed makes no difference
    Host a, b;
    a.s.seed = 1; b.s.seed = 999;
    a.play (kBar * 4, 512); b.play (kBar * 4, 512);
    CHECK (pattern (a.ons(), 0, 16) == pattern (b.ons(), 0, 16), "randomness 0 ignores the seed");

    // Without a cycle, each pattern of the song has its own draw, and Play starts the same again
    Host h;
    h.s.randomness = 255;
    h.play (kBar * 4, 512);
    const auto first = pattern (h.ons(), 0, 16);
    CHECK (pattern (h.ons(), 0, 4) != pattern (h.ons(), 4, 8) || pattern (h.ons(), 4, 8) != pattern (h.ons(), 8, 12), "bars differ");
    h.playing = false; h.play (4800, 512);
    h.playing = true; h.ppq = 0.0; h.events.clear();
    h.play (kBar * 4, 512);
    CHECK (pattern (h.ons(), 0, 16) == first, "the second Play is the same as the first");
}

// Cycles: every pass has the same steps, nothing missing or doubled at the join.
static void testCycle()
{
    for (const bool splits : { false, true })
        for (const int size : { 64, 480, 512, 1024, 4096 })
            for (const double start : { 0.0, 4.0, 2.0 })
                for (const double length : { 4.0, 1.0, 3.0, 0.5 })
                {
                    Host h;
                    h.looping = true; h.splitsAtCycle = splits;
                    h.loopStart = start; h.loopEnd = start + length; h.ppq = start;
                    for (int i = 0; i < 3; ++i) h.s.density[i] = 255;
                    const long long pass = (long long) std::llround (length * 24000.0);
                    h.play (pass * 5, size);
                    const auto ons = h.ons();
                    // what one straight run through the same stretch gives
                    Host straight;
                    straight.ppq = start;
                    for (int i = 0; i < 3; ++i) straight.s.density[i] = 255;
                    straight.play (pass, size);
                    const size_t each = straight.ons().size();
                    size_t whole = 0;
                    for (const auto& e : ons) whole += e.sample < pass * 5 - 2;
                    CHECK (std::llabs ((long long) whole - (long long) (each * 5)) == 0, "cycle %.1f+%.1f block %d split %d: %zu notes, want %zu",
                           start, length, size, (int) splits, whole, each * 5);
                    CHECK (h.engine.currentPass() >= 4, "passes counted: %d", h.engine.currentPass());
                }
}

static void testTransport()
{
    // Stop ends everything at once and stays quiet
    Host h;
    for (int i = 0; i < 3; ++i) h.s.density[i] = 255;
    h.play (3000 * 4 + 100, 100);
    CHECK (h.sounding() > 0, "something is sounding just after a step");
    h.playing = false;
    h.run (512);
    CHECK (h.sounding() == 0, "stop leaves %d notes", h.sounding());
    const size_t n = h.events.size();
    h.play (48000, 512);
    CHECK (h.events.size() == n, "notes while stopped");

    // A jump ends what sounds and plays no burst of skipped steps
    h.playing = true; h.ppq = 0.0;
    h.play (3000 * 4 + 100, 100);
    h.ppq = 100.0;
    const size_t before = h.events.size();
    h.run (512);
    int offs = 0, ons = 0;
    for (size_t k = before; k < h.events.size(); ++k) (h.events[k].on ? ons : offs)++;
    CHECK (offs > 0 && ons <= 3, "jump: %d offs %d ons", offs, ons);
    h.ppq = 1.0;
    h.run (512);
    CHECK (h.sounding() <= 3, "after jumping back");

    // Starting in the middle of the song lands on the same drums as playing through
    Host through, later;
    through.s.randomness = later.s.randomness = 200;
    through.play (kBar * 6, 512);
    later.ppq = 16.0;
    later.play (kBar * 2, 512);
    CHECK (pattern (through.ons(), 16, 24) == pattern (later.ons(), 16, 24), "start at bar 5");
    Host mid;
    mid.ppq = 17.3;
    mid.play (kBar, 512);
    Host full;
    full.play (kBar * 6, 512);
    CHECK (pattern (mid.ons(), 17.5, 20.0) == pattern (full.ons(), 17.5, 20.0), "start between beats");

    // Count-in: positions before bar 1
    Host count;
    count.ppq = -4.0;
    count.play (kBar * 2, 512);
    CHECK (pattern (count.ons(), -4, 0) == pattern (count.ons(), 0, 4), "the count-in plays the same bar");

    // Tempo changes and a tempo ramp follow the song position without restarting
    Host ramp;
    ramp.s.randomness = 200; ramp.looping = true; ramp.loopStart = 0; ramp.loopEnd = 8;
    ramp.play (kBar * 2 + 10, 512);
    const int passBefore = ramp.engine.currentPass();
    for (int k = 0; k < 60; ++k) { ramp.bpm = 120.0 + k * 3.0; ramp.run (1024); }
    for (int k = 0; k < 20; ++k) { ramp.bpm = k % 2 ? 60.0 : 200.0; ramp.run (4096); }
    CHECK (ramp.engine.currentPass() >= passBefore, "a tempo change restarted the passes (%d, was %d)", ramp.engine.currentPass(), passBefore);

    // A host that reports a slightly late position at the tempo change is not a jump
    Host drift;
    drift.looping = true; drift.loopStart = 0; drift.loopEnd = 4;
    drift.play (kBar + kBar / 2, 1024);
    drift.bpm = 180.0;
    drift.ppq += 0.03;
    drift.run (1024);
    CHECK (drift.engine.currentPass() == 1, "pass %d after a tempo step", drift.engine.currentPass());

    // Bypass, reset and All Notes Off all end the notes
    for (int what = 0; what < 3; ++what)
    {
        Host b;
        for (int i = 0; i < 3; ++i) b.s.density[i] = 255;
        b.play (3000 * 4 + 100, 100);
        b.blockSamples = 512; b.blockPpq = b.ppq;
        if (what == 0) b.engine.bypass (b);
        if (what == 1) b.engine.allNotesOff (b);
        if (what == 2) { b.engine.reset(); b.engine.process (b.s, b.makeBlock (512), b); }
        b.settle();
        if (what < 2) CHECK (b.sounding() == 0, "way %d leaves %d notes", what, b.sounding());
        b.play (kBar, 512);
        CHECK (b.ons().size() > 40, "plays on afterwards (way %d)", what);
    }
}

// Random settings, transport and host calls, block after block: never a stuck or doubled note.
static void testFuzz()
{
    std::mt19937 rng (12345);
    auto pick = [&rng] (int lo, int hi) { return lo + (int) (rng() % (unsigned) (hi - lo + 1)); };
    for (int run = 0; run < 300; ++run)
    {
        Host h;
        const double rates[] = { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 };
        h.rate = rates[pick (0, 4)];
        for (int block = 0; block < 600; ++block)
        {
            if (pick (0, 3) == 0)
            {
                h.s.mode = pick (0, 1); h.s.x = pick (0, 255); h.s.y = pick (0, 255); h.s.randomness = pick (0, 255);
                for (int i = 0; i < 3; ++i)
                {
                    h.s.density[i] = pick (0, 255); h.s.length[i] = pick (1, 32);
                    h.s.note[i] = pick (0, 3) == 0 ? 36 : pick (0, 127);
                }
                h.s.swing = pick (0, 100); h.s.resolution = pick (0, 2); h.s.seed = pick (1, 9999); h.s.cycle = pick (0, 1);
                h.s.velocity = pick (1, 127); h.s.accentVelocity = pick (1, 127); h.s.accents = pick (0, 1); h.s.channel = pick (1, 16);
            }
            if (pick (0, 40) == 0) h.playing = ! h.playing;
            if (pick (0, 30) == 0) h.ppq = pick (-16, 400) * 0.25 + (pick (0, 3) == 0 ? 0.001 * pick (0, 999) : 0.0);
            if (pick (0, 30) == 0) h.bpm = pick (20, 990);
            if (pick (0, 40) == 0)
            {
                h.looping = ! h.looping;
                h.loopStart = pick (0, 32) * 0.25;
                h.loopEnd = h.loopStart + (pick (0, 5) == 0 ? 0.03 : pick (1, 32) * 0.25);
                h.splitsAtCycle = pick (0, 1) == 1;
            }
            h.blockSamples = 8192; h.blockPpq = h.ppq;
            if (pick (0, 200) == 0) { h.engine.bypass (h); h.settle(); }
            if (pick (0, 200) == 0) { h.engine.allNotesOff (h); h.settle(); }
            if (pick (0, 200) == 0) h.engine.reset();
            const int n = pick (0, 9) == 0 ? pick (1, 8) : pick (1, 8192);
            h.run (n);
            CHECK (h.sounding() <= 6 && h.sounding() == h.engine.soundingCount(), "sounding %d, engine says %d", h.sounding(), h.engine.soundingCount());
            if (h.events.size() > 4000) h.events.clear();
        }
        h.playing = false;
        h.run (512);
        CHECK (h.sounding() == 0, "run %d ends with %d notes stuck", run, h.sounding());
    }
}

// Ten minutes of music in blocks of 64 samples at 48 kHz, everything busy.
static void testSpeed()
{
    struct Count final : trig::Sink
    {
        long long n = 0;
        void note (int, bool, int, int, int) override { ++n; }
    } count;
    trig::Engine engine;
    trig::Settings s;
    s.randomness = 255; s.swing = 70;
    for (int i = 0; i < 3; ++i) s.density[i] = 255;
    const long long total = 600LL * 48000;
    const auto t0 = std::chrono::steady_clock::now();
    for (long long pos = 0; pos < total; pos += 64)
    {
        trig::Block b;
        b.playing = b.havePosition = true; b.numSamples = 64; b.sampleRate = 48000.0; b.bpm = 140.0;
        b.ppq = (double) pos * 140.0 / 60.0 / 48000.0;
        s.x = (int) ((pos / 640) & 255);                    // a knob on the move
        engine.process (s, b, count);
    }
    const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    std::printf ("::notice title=engine speed::10 minutes of music in %.3f s (limit 0.600 s), %lld note events\n", seconds, count.n);
    CHECK (seconds < 0.6, "too slow: %.3f s", seconds);
    CHECK (count.n > 10000, "only %lld events", count.n);
}

int main()
{
    testBasics();
    testSwing();
    testBlocks();
    testRandomness();
    testCycle();
    testTransport();
    testFuzz();
    testSpeed();
    std::printf ("::notice title=engine tests::%lld checks, %lld failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
