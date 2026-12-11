#include "Parameters.h"

namespace TmParams
{
const char* const densityIds[3] = { "densityBass", "densitySnare", "densityHat" };
const char* const lengthIds[3]  = { "lengthBass", "lengthSnare", "lengthHat" };
const char* const noteIds[3]    = { "noteBass", "noteSnare", "noteHat" };
const char* const partNames[3]  = { "Bass Drum", "Snare", "Hi-Hat" };

juce::String percentText (int v) { return juce::String ((v * 100 + 127) / 255) + "%"; }

juce::String swingText (int percent)
{
    const int a = trig::swingAmount (percent);                     // 0..42 out of 128
    const int first = ((128 + a) * 100 + 128) / 256;
    return juce::String (first) + " : " + juce::String (100 - first);
}

juce::String noteName (int note)
{
    static const char* const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[note % 12]) + juce::String (note / 12 - 2) + " (" + juce::String (note) + ")";
}

namespace
{
    using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;
    using IntAttributes = juce::AudioParameterIntAttributes;

    void addChoice (Layout& l, const char* id, const juce::String& name, const juce::StringArray& items, int def)
    {
        l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, items, def));
    }
    void addInt (Layout& l, const char* id, const juce::String& name, int lo, int hi, int def, IntAttributes attributes = {})
    {
        l.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { id, 1 }, name, lo, hi, def, attributes));
    }
    IntAttributes percent()
    {
        return IntAttributes()
            .withStringFromValueFunction ([] (int v, int) { return percentText (v); })
            .withValueFromStringFunction ([] (const juce::String& s) {
                return juce::jlimit (0, 255, (juce::roundToInt (s.getFloatValue()) * 255 + 50) / 100); });
    }
}

Layout createLayout()
{
    Layout l;
    const trig::Settings d;
    addChoice (l, mode, "Mode", { "Drums", "Euclidean" }, d.mode);
    addInt (l, mapX, "Map X", 0, 255, d.x, percent());
    addInt (l, mapY, "Map Y", 0, 255, d.y, percent());
    addInt (l, randomness, "Randomness", 0, 255, d.randomness, percent());
    for (int i = 0; i < 3; ++i)
        addInt (l, densityIds[i], juce::String (partNames[i]) + " Density", 0, 255, d.density[i], percent());
    for (int i = 0; i < 3; ++i)
        addInt (l, lengthIds[i], juce::String (partNames[i]) + " Length", 1, 32, d.length[i]);
    addInt (l, swing, "Swing", 0, 100, d.swing, IntAttributes()
                .withStringFromValueFunction ([] (int v, int) { return swingText (v); })
                .withValueFromStringFunction ([] (const juce::String& s) {
                    // "66 : 34" (or just 66) is the first 1/16's share; the nearest setting that shows it
                    const int share = juce::jlimit (50, 66, s.getIntValue());
                    for (int v = 0; v <= 100; ++v)
                        if (swingText (v).getIntValue() >= share) return v;
                    return 100; }));
    addChoice (l, resolution, "Resolution", { "4", "8", "24" }, d.resolution);
    addInt (l, seed, "Seed", 1, 9999, d.seed);
    addChoice (l, cycle, "Cycle", { "Evolve", "Repeat" }, d.cycle);
    for (int i = 0; i < 3; ++i)
        addInt (l, noteIds[i], juce::String (partNames[i]) + " Note", 0, 127, d.note[i], IntAttributes()
                    .withStringFromValueFunction ([] (int v, int) { return noteName (v); })
                    .withValueFromStringFunction ([] (const juce::String& s) {
                        for (int n = 0; n <= 127; ++n)
                            if (noteName (n).startsWithIgnoreCase (s.trim() + " ") || noteName (n) == s.trim()) return n;
                        return juce::jlimit (0, 127, s.getIntValue()); }));
    addInt (l, velocity, "Normal Velocity", 1, 127, d.velocity);
    addInt (l, accentVelocity, "Accent Velocity", 1, 127, d.accentVelocity);
    addChoice (l, accents, "Accents", { "Each Part", "Common" }, d.accents);
    addInt (l, channel, "MIDI Channel", 1, 16, d.channel);
    return l;
}

trig::Settings read (const juce::AudioProcessorValueTreeState& apvts)
{
    auto v = [&] (const char* id) { return juce::roundToInt (apvts.getRawParameterValue (id)->load()); };
    trig::Settings s;
    s.mode = v (mode);
    s.x = v (mapX);
    s.y = v (mapY);
    s.randomness = v (randomness);
    for (int i = 0; i < 3; ++i)
    {
        s.density[i] = v (densityIds[i]);
        s.length[i] = v (lengthIds[i]);
        s.note[i] = v (noteIds[i]);
    }
    s.swing = v (swing);
    s.resolution = v (resolution);
    s.seed = v (seed);
    s.cycle = v (cycle);
    s.velocity = v (velocity);
    s.accentVelocity = v (accentVelocity);
    s.accents = v (accents);
    s.channel = v (channel);
    return s;
}
}
