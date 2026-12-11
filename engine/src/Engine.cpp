// See include/trig/Engine.h. GPL-3.0-or-later.

#include "trig/Engine.h"

#include <algorithm>
#include <cmath>

namespace trig
{
    // The first step that starts at or after the given time.
    static long long firstStepFrom (double time, int amount)
    {
        long long n = (long long) std::floor (time * 8.0) - 4;
        while (stepTime (n, amount) < time) ++n;
        return n;
    }

    int Engine::offsetOf (double time, const Segment& g)
    {
        const double o = (double) g.offset + (time - g.from) / g.qps;
        if (! (o > (double) g.offset)) return std::min (g.offset, g.last);
        if (o >= (double) g.last) return g.last;
        return std::min (g.last, (int) std::lround (o));
    }

    void Engine::endVoice (Voice& v, int offset, Sink& out)
    {
        if (! v.on) return;
        v.on = false;
        out.note (offset, false, v.channel, v.pitch, 0);
    }

    void Engine::endAll (int offset, Sink& out)
    {
        for (auto& v : voices) endVoice (v, offset, out);
    }

    // Ends, earliest first, every note due before upTo (or at it).
    void Engine::flush (double upTo, const Segment& g, Sink& out)
    {
        for (;;)
        {
            Voice* best = nullptr;
            for (auto& v : voices)
                if (v.on && v.off <= upTo && (best == nullptr || v.off < best->off)) best = &v;
            if (best == nullptr) return;
            endVoice (*best, offsetOf (std::max (best->off, g.from), g), out);
        }
    }

    int Engine::soundingCount() const
    {
        int n = 0;
        for (const auto& v : voices) n += v.on ? 1 : 0;
        return n;
    }

    void Engine::bypass (Sink& out)
    {
        endAll (0, out);
        allOffPending = false;
        wasRunning = false;
        overshoot = -1.0;
    }

    void Engine::playStep (const Settings& s, long long step, double time, int amount, const Segment& g, Sink& out)
    {
        // At 4 pulses per quarter note the module only ever lands on the even steps.
        if (s.resolution == kRes4 && (step & 1) != 0) return;
        shownStep = step;

        Hits hits;
        if (s.mode == kModeEuclidean)
        {
            for (auto& l : lift) l = 0;
            latched = false;
            if ((step & 1) != 0) return;                    // Euclidean mode moves on 1/16 notes
            hits = euclideanHits (floorDiv (step, 2), s.length, s.density);
        }
        else
        {
            const long long pattern = floorDiv (step, kSteps);
            const int effectivePass = s.cycle == kCycleEvolve ? pass : 0;
            if (! latched || pattern != latchedPattern || effectivePass != latchedPass)
            {
                latched = true;
                latchedPattern = pattern;
                latchedPass = effectivePass;
                latchedRandomness = s.randomness;
            }
            for (int i = 0; i < kParts; ++i)
                lift[i] = perturbationFrom (randomByte (s.seed, pattern, effectivePass, i), latchedRandomness);
            hits = drumHits (floorMod (step, kSteps), s.x, s.y, s.density, lift);
        }
        if (hits.hit == 0) return;

        const uint8_t accented = accentedParts (hits, s.accents);
        const int offset = offsetOf (std::max (time, g.from), g);
        const double offTime = std::max (time, g.from) + 0.5 * (stepTime (step + 1, amount) - stepTime (step, amount));
        const int channel = std::max (1, std::min (16, s.channel));

        // Parts set to the same note share one note-on, at the higher velocity.
        int pitches[kParts], velocities[kParts], count = 0;
        for (int i = 0; i < kParts; ++i)
        {
            if ((hits.hit & (1 << i)) == 0) continue;
            const int pitch = std::max (0, std::min (127, s.note[i]));
            const int velocity = std::max (1, std::min (127, (accented & (1 << i)) != 0 ? s.accentVelocity : s.velocity));
            int at = 0;
            while (at < count && pitches[at] != pitch) ++at;
            if (at == count) { pitches[count] = pitch; velocities[count] = velocity; ++count; }
            else velocities[at] = std::max (velocities[at], velocity);
        }
        for (int k = 0; k < count; ++k)
        {
            for (auto& v : voices)
                if (v.on && v.channel == channel && v.pitch == pitches[k]) endVoice (v, offset, out);    // strike it again
            Voice* slot = nullptr;
            for (auto& v : voices)
                if (! v.on) { slot = &v; break; }
            if (slot == nullptr)
            {
                slot = &voices[0];
                for (auto& v : voices)
                    if (v.off < slot->off) slot = &v;
                endVoice (*slot, offset, out);
            }
            out.note (offset, true, channel, pitches[k], velocities[k]);
            slot->on = true;
            slot->channel = channel;
            slot->pitch = pitches[k];
            slot->off = offTime;
        }
    }

    void Engine::render (const Settings& s, const Segment& g, Sink& out)
    {
        const int amount = swingAmount (std::max (0, std::min (100, s.swing)));
        // Normally one or two steps; the guard only matters if a host hands over a nonsense block.
        for (int guard = 0; guard < 100000; ++guard)
        {
            const long long n = lastStep + 1;
            const double t = stepTime (n, amount);
            if (! (t < g.to - 1.0e-9)) break;
            flush (std::max (t, g.from), g, out);
            playStep (s, n, t, amount, g, out);
            lastStep = n;
        }
        flush (g.to - 1.0e-9, g, out);                      // notes that end inside this stretch
    }

    void Engine::process (const Settings& s, const Block& b, Sink& out)
    {
        const bool run = b.playing && b.havePosition && b.sampleRate > 0.0 && std::isfinite (b.ppq) && std::fabs (b.ppq) < 1.0e9;
        if (b.numSamples <= 0) return;                      // nowhere to put a note: wait for a real block

        if (allOffPending) { endAll (0, out); allOffPending = false; }
        if (! run)
        {
            endAll (0, out);
            wasRunning = false;
            overshoot = -1.0;
            for (auto& l : lift) l = 0;
            return;
        }

        const double bpm = std::isfinite (b.bpm) && b.bpm > 0.0 ? std::min (b.bpm, 1000.0) : 120.0;
        const double qps = bpm / 60.0 / b.sampleRate;
        const double p0 = b.ppq;
        double p1 = p0 + b.numSamples * qps;
        const bool loop = b.looping && std::isfinite (b.loopStart) && std::isfinite (b.loopEnd)
                          && b.loopEnd > b.loopStart + kJumpTolerance;
        const int amount = swingAmount (std::max (0, std::min (100, s.swing)));

        bool restart = false;
        double from = p0;
        if (! wasRunning)
        {
            pass = 0;
            restart = true;
        }
        else if (std::fabs (p0 - expected) > kJumpTolerance + std::fabs (qps - previousQps) * previousSamples)
        {
            if (loop && overshoot >= 0.0 && p0 >= b.loopStart - kJumpTolerance && p0 <= b.loopStart + overshoot + kJumpTolerance)
            {
                // The last block already played past the cycle end into the start: carry on, nothing to repeat.
            }
            else if (loop && std::fabs (p0 - b.loopStart) <= kJumpTolerance && expected >= b.loopEnd - kJumpTolerance)
            {
                endAll (0, out);                            // the cycle came round between two blocks
                ++pass;
                restart = true;
                from = std::min (p0, b.loopStart);
            }
            else
            {
                endAll (0, out);                            // a jump
                pass = 0;
                restart = true;
            }
        }
        else if (fresh)
        {
            pass = 0;                                       // reset, then Play from where it stopped
        }
        if (restart)
        {
            lastStep = firstStepFrom (from - kStartTolerance, amount) - 1;
            shownStep = lastStep + 1;
            latched = false;
        }
        wasRunning = true;
        fresh = false;
        previousQps = qps;
        previousSamples = b.numSamples;

        const int last = b.numSamples - 1;
        Segment g { p0, p1, qps, 0, last };
        bool wrapped = false;
        // A block that runs over the cycle end continues from the cycle start (several times for a tiny cycle).
        for (int turns = 0; loop && turns < 64 && g.from < b.loopEnd - 1.0e-9 && g.to > b.loopEnd + 1.0e-9; ++turns)
        {
            const double over = g.to - b.loopEnd;
            Segment before = g;
            before.to = b.loopEnd;
            render (s, before, out);
            const int at = offsetOf (b.loopEnd, g);
            endAll (at, out);
            ++pass;
            latched = false;
            lastStep = firstStepFrom (b.loopStart - kStartTolerance, amount) - 1;
            g = { b.loopStart, b.loopStart + over, qps, at, last };
            wrapped = true;
        }
        render (s, g, out);
        expected = g.to;
        overshoot = wrapped ? g.to - b.loopStart : -1.0;
    }
} // namespace trig
