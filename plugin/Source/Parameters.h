// Every control of TrigMatrix, as Logic sees it.
//
// IMPORTANT: these ids, their order, ranges and menu lists were fixed in the first build (0.1.0) and must never
// change. Saved projects and automation refer to them. If something must be added one day, add it at the END with
// ParameterID version 2. The check program holds a golden copy of this list.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <trig/Engine.h>

namespace TmParams
{
    inline constexpr const char* mode           = "mode";           // Drums / Euclidean
    inline constexpr const char* mapX           = "mapX";           // 0..255, shown as %
    inline constexpr const char* mapY           = "mapY";
    inline constexpr const char* randomness     = "randomness";     // 0..255, shown as %
    extern const char* const densityIds[3];                         // densityBass, densitySnare, densityHat
    extern const char* const lengthIds[3];                          // lengthBass, lengthSnare, lengthHat
    inline constexpr const char* swing          = "swing";          // 0..100, shown as the share of the two 1/16 notes
    inline constexpr const char* resolution     = "resolution";     // 4 / 8 / 24 pulses per quarter note
    inline constexpr const char* seed           = "seed";           // 1..9999
    inline constexpr const char* cycle          = "cycle";          // Evolve / Repeat
    extern const char* const noteIds[3];                            // noteBass, noteSnare, noteHat
    inline constexpr const char* velocity       = "velocity";
    inline constexpr const char* accentVelocity = "accentVelocity";
    inline constexpr const char* accents        = "accents";        // Each part / Common
    inline constexpr const char* channel        = "channel";        // 1..16

    extern const char* const partNames[3];                          // Bass Drum, Snare, Hi-Hat

    juce::String percentText (int value0to255);
    juce::String swingText (int percent);                           // "50 : 50" .. "66 : 34"
    juce::String noteName (int note);                               // Logic's names: 60 = C3

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // The current values, for the engine and the panel.
    trig::Settings read (const juce::AudioProcessorValueTreeState& apvts);
}
