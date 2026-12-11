// TrigMatrix engine: the host's song position in, drum notes out. Plain C++17, no JUCE, no allocation.
//
// Rules (also in the README):
//   - The step that plays is worked out from the host's song position (1/32 step n starts at n/8 quarter notes, moved
//     by Swing). Nothing is counted from when the plugin started, so any start, jump or cycle lands on the same drums.
//   - Every note-on is remembered with its channel and pitch, and its note-off comes from that record: half a step
//     later, or at once on stop, jump, cycle end, reset or bypass. Changing a control never leaves a note on.
//   - Randomness is drawn once per pattern (4 quarter notes) and part, from the Seed, the pattern's number in the song
//     and the cycle pass (Evolve) or without the pass (Repeat). The pass is 0 when Play is pressed.
//   - The Randomness amount is taken at the first step of a pattern that is played (as the module takes it).

#pragma once

#include "trig/Pattern.h"

namespace trig
{
    enum { kModeDrums = 0, kModeEuclidean = 1 };
    enum { kRes4 = 0, kRes8 = 1, kRes24 = 2 };
    enum { kCycleEvolve = 0, kCycleRepeat = 1 };
    enum { kAccentsEach = 0, kAccentsCommon = 1 };

    struct Settings
    {
        int mode = kModeDrums;
        int x = 128, y = 128;                       // 0..255
        int randomness = 0;                         // 0..255
        int density[kParts] = { 128, 128, 128 };    // 0..255
        int length[kParts] = { 16, 11, 7 };         // 1..32 (Euclidean)
        int swing = 0;                              // 0..100
        int resolution = kRes24;
        int seed = 1;                               // 1..9999
        int cycle = kCycleEvolve;
        int note[kParts] = { 36, 38, 42 };
        int velocity = 90, accentVelocity = 120;
        int accents = kAccentsEach;
        int channel = 9;                            // 1..16
    };

    // What the host says at the start of an audio block.
    struct Block
    {
        bool playing = false;
        bool havePosition = false;
        bool looping = false;
        double ppq = 0.0;               // quarter notes; bar 1 beat 1 = 0
        double bpm = 120.0;
        double sampleRate = 48000.0;
        double loopStart = 0.0, loopEnd = 0.0;
        int numSamples = 0;
    };

    struct Sink
    {
        virtual ~Sink() = default;
        virtual void note (int offset, bool on, int channel, int pitch, int velocity) = 0;
    };

    // The parts (bit i) of a step that go out accented, for the Accents setting.
    inline uint8_t accentedParts (const Hits& h, int accents)
    {
        if (accents == kAccentsCommon) return h.accent != 0 ? h.hit : (uint8_t) 0;
        return (uint8_t) (h.accent & h.hit);
    }

    inline constexpr double kJumpTolerance = 0.02;      // quarter notes: a bigger surprise in the position is a jump
    inline constexpr double kStartTolerance = 0.002;    // a step this far behind the start position still plays

    class Engine
    {
    public:
        void process (const Settings& s, const Block& block, Sink& out);
        // The host reset or re-prepared the plugin: the next block ends every note and starts afresh.
        void reset() { allOffPending = true; fresh = true; }
        // Bypassed: end every note now; when processing resumes it starts afresh from the song position.
        void bypass (Sink& out);
        // All Notes Off from the host: end every note now and carry on.
        void allNotesOff (Sink& out) { endAll (0, out); }

        // For the panel and the checks.
        bool running() const { return wasRunning; }
        long long currentStep() const { return shownStep; }          // the last step played (valid while running)
        int currentPass() const { return pass; }
        uint8_t perturbation (int part) const { return lift[part]; }
        int soundingCount() const;

    private:
        static constexpr int kVoices = 6;
        struct Voice { bool on = false; int channel = 0, pitch = 0; double off = 0.0; };
        struct Segment { double from, to, qps; int offset, last; };

        Voice voices[kVoices];
        bool wasRunning = false, allOffPending = false, fresh = true;
        double expected = 0.0, overshoot = -1.0;
        double previousQps = 0.0;
        int previousSamples = 0;
        long long lastStep = 0, shownStep = 0;
        int pass = 0;
        bool latched = false;
        long long latchedPattern = 0;
        int latchedPass = 0, latchedRandomness = 0;
        uint8_t lift[kParts] = { 0, 0, 0 };

        void endVoice (Voice& v, int offset, Sink& out);
        void endAll (int offset, Sink& out);
        void flush (double upTo, const Segment& g, Sink& out);
        void playStep (const Settings& s, long long step, double time, int amount, const Segment& g, Sink& out);
        void render (const Settings& s, const Segment& g, Sink& out);
        static int offsetOf (double time, const Segment& g);
    };
} // namespace trig
