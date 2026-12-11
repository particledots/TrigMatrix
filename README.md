# TrigMatrix

A drum-pattern MIDI effect for Logic Pro (AU, with a VST3 alongside): three parts (bass drum, snare, hi-hat), locked to
Logic's song position, sending notes to whatever drum instrument sits after it.

It is a port of the open-source firmware of **Mutable Instruments Grids**, a topographic drum sequencer by
**Emilie Gillet** (github.com/pichenettes/eurorack, folder `grids`, GPL-3.0). **The code has been changed**: it was
rewritten as portable C++, it follows a song position instead of counting clock pulses, and it is controlled by plugin
parameters. TrigMatrix is **not affiliated with Mutable Instruments** and does not use their names or artwork.

Status: **version 0.1.0, finished. Tested in Logic Pro and working.**

Tested by Bryn (reported 2026-12-11) on both test Macs, an M4 Mac mini (macOS Tahoe, Logic Pro 11.2.2) and an Intel Mac
(macOS 12.7.8, Logic Pro 10.7.8): installing, the default beat, Map X / Y, density and swing while playing, Euclidean
mode and back, Randomness with Cycle Repeat and Evolve, stop, restarts and playhead jumps, and saving and reopening the
project with its zoom size. Everything behaved as described, with no issues.

## Install

Take `TrigMatrix-macOS` from the newest green run on the Actions page, unzip, and double-click
`Install-Unofficial-Plugin.command` (installs the Audio Unit). In Logic: MIDI FX slot > Audio Units > particledots >
TrigMatrix. Works on Apple Silicon and Intel Macs, macOS 11 or newer.

## The controls

**Mode** is Drums or Euclidean.

| Control | What it does | Default |
|---|---|---|
| Map X, Map Y | (Drums) a point on a 5 x 5 map of stored drum patterns; between points the neighbours are blended | 50 %, 50 % |
| Density (each part) | how many of the part's steps play; 0 % is silent | 50 % |
| Length (each part) | (Euclidean) the cycle length, 1 to 32 sixteenth notes; Density spreads that many hits evenly | 16, 11, 7 |
| Randomness | (Drums) lifts each part by a random amount, drawn once per pattern, so more or other steps play | 0 % |
| Swing | the first of each pair of sixteenths is longer, from 50 : 50 to 66 : 34 | 50 : 50 |
| Resolution | 4, 8 or 24 pulses per quarter note. 4 plays only the sixteenth steps; 8 and 24 sound the same | 24 |
| Seed, New Seed | chooses the random draws; saved with the project | 1 |
| Cycle | with Logic's cycle on: Evolve draws new randomness on each pass, Repeat does not | Evolve |
| Bass drum, Snare, Hi-hat | the note each part sends (Logic names: C3 = 60) | C1, D1, F#1 |
| Channel | MIDI channel | 9 |
| Normal, Accent | the two velocities | 90, 120 |
| Accents | Each part: a part's own strong hit is accented. Common: an accent on any part lifts every hit on that step | Each part |

A control that does nothing at the moment is dimmed. The Zoom menu (75 to 200 %) is saved with the project.

Where an accent comes from: in Drums mode, a step whose stored level is very high; in Euclidean mode, the first step of
a part's cycle (as on the module).

## Behaviour

- **Steps come from Logic's song position.** A drum pattern is 32 steps of a 1/32 note: four quarter notes (one bar of
  4/4). Bar 1 beat 1 is step 1. Starting anywhere, jumping or cycling lands on the same drums. In other time signatures
  the pattern is still four quarter notes long, and the panel says PATTERN instead of BAR.
- **Repeatable.** The same Seed, settings and play start position give the same drums, so a bounce matches what you
  heard. Pressing Play starts the cycle passes again from the first.
- **Notes** last half a step. Stop, a jump, the end of the cycle, bypass, a reset and All Notes Off end every note
  TrigMatrix has sent. Nothing is caught up after a jump.
- **Incoming MIDI**, including keys you play, passes through unchanged. Playing a key does not change the pattern.
- Notes only: no controller messages are sent.
- Changes to controls take effect from the next step. Values are read once per step, so automation needs no smoothing.

## From the module to the plugin

| Module | TrigMatrix |
|---|---|
| Map X, Map Y knobs and CV inputs | Map X, Map Y (automate them in Logic) |
| Three Fill (density) knobs and CV | Density for each part |
| Chaos knob | Randomness |
| Chaos knob in Euclidean mode / lengths | Length for each part |
| Tempo knob and clock input | Logic's tempo and song position |
| Reset input and button | Logic's play position |
| Three trigger outputs | three notes |
| Accent outputs | accent velocity |
| Swing, resolution and drum / Euclidean settings (button menu) | Swing, Resolution, Mode, Accents controls |

## What was left out (Later list, not built unless asked)

Internal clock, tap tempo, a reset control, trigger or gate choice, clock and reset outputs, half and double speed,
extra notes for accent and clock.

## The panel

The "gold sections" look of Anamnesis 0.3.1 (black panel, gold hairline frames, cream knob caps, blue lamps as the only
colour). The map shows the X / Y point; each part's lane shows which steps play, which are accented, and the step
playing now.

## Checks that run on every push

- **Firmware comparison:** the module's own `pattern_generator.cc` and `resources.cc`, unchanged, are compiled next to
  the engine (`engine/tests/firmware/`, with stand-ins for the chip) and compared: every X/Y position, step and part;
  every density value; random settings with the same random bytes; every Euclidean length and density; and the whole
  engine against the firmware's own clock at all three resolutions.
- **Engine tests:** timing, swing, any block size and sample rate, repeatability, cycle joins, stop, jumps, count-in,
  tempo changes, bypass and reset, a stuck-note fuzz, and a speed limit (ten minutes of music in 64-sample blocks must
  take under 0.6 s).
- **Plugin check:** the golden control list and saved project of every version, the MIDI path and pass-through, a
  stuck-note fuzz through the plugin, and the panel (title and texts fit, nothing overlaps, lanes match what plays,
  drawing cost).
- **On macOS:** universal build, Apple's `auval` and Tracktion's `pluginval` (level 5, AU and VST3).

## Building

`cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build`. JUCE 8.0.17-security is downloaded by CMake.
`engine/` is plain C++17 with no JUCE.

## Licence and credits

GPL-3.0-or-later (`LICENSE`). Pattern logic and pattern tables © 2011-2012 Emilie Gillet (GPL-3.0-or-later), changed.
JUCE is used under its GPL-compatible open-source licence (AGPLv3). Fonts: Space Grotesk and Marcellus, SIL Open Font
License (`plugin/Fonts/`).
