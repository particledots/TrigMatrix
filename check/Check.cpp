// TrigMatrixCheck: runs the plugin layer without a host. The build workflow runs it on every push and fails if any
// check fails.
//
//   1. The control list is exactly what every shipped version had (ids, order, ranges, defaults, menu lists): golden
//      files layout-<version>.txt. Projects saved by each version (state-<version>.xml, every control away from its
//      default) load unchanged.
//   2. It is a MIDI effect: no audio buses, MIDI in and out, no latency, no tail.
//   3. The MIDI path through the real plugin: the default drums on channel 9, other MIDI passed on unchanged, stop,
//      bypass, reset and All Notes Off end every note, and the plugin gives the same notes as the engine alone.
//   4. Stuck-note fuzz through the real plugin: random controls, transport, block sizes, host calls.
//   5. Saved state: every control, the Seed and the window size come back.
//   6. The panel: the title fits inside its ornaments at five sizes (measured in the drawn pixels); every text is inside
//      the panel and none touches another or a control; no controls overlap; what the lanes show is what plays; the
//      fixed artwork is a stored picture and the live update is much lighter than drawing the whole panel.
//      --snapshot <folder> writes pictures of it.

#include "PluginEditor.h"
#include "Controls.h"
#include "PluginProcessor.h"
#include "Parameters.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <vector>

static int checks = 0, failures = 0;

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (! (cond)) {                                                    \
            ++failures;                                                    \
            if (failures < 30) {                                           \
                std::printf ("FAIL line %d: %s   ", __LINE__, #cond);      \
                std::printf (__VA_ARGS__);                                 \
                std::printf ("\n");                                        \
            }                                                              \
        }                                                                  \
    } while (0)

using Processor = TrigMatrixAudioProcessor;

static std::vector<juce::RangedAudioParameter*> allParams (Processor& proc)
{
    std::vector<juce::RangedAudioParameter*> v;
    for (auto* base : proc.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (base)) v.push_back (p);
    return v;
}
static juce::RangedAudioParameter* param (Processor& proc, const char* id) { return proc.getValueTreeState().getParameter (id); }
static int steps (juce::RangedAudioParameter* p)
{
    const auto& r = p->getNormalisableRange();
    return juce::roundToInt ((r.end - r.start) / juce::jmax (1.0f, r.interval)) + 1;
}
// Set a control to its real value (a number, or the index of a menu entry).
static void set (Processor& proc, const char* id, int value)
{
    auto* p = param (proc, id);
    p->setValueNotifyingHost (p->convertTo0to1 ((float) value));
}
static int get (juce::RangedAudioParameter* p) { return juce::roundToInt (p->convertFrom0to1 (p->getValue())); }

// A play head we can move.
struct FakePlayHead final : juce::AudioPlayHead
{
    bool playing = false, looping = false;
    double ppq = 0.0, bpm = 120.0, loopStart = 0.0, loopEnd = 4.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setPpqPosition (ppq);
        info.setBpm (bpm);
        info.setIsLooping (looping);
        info.setLoopPoints (LoopPoints { loopStart, loopEnd });
        info.setTimeSignature (TimeSignature { 4, 4 });
        return info;
    }
};

struct Out { long long sample; int pos; juce::MidiMessage m; };

// The plugin in a pretend host.
struct Rig
{
    Processor proc;
    FakePlayHead head;
    double rate = 48000.0;
    long long clock = 0;
    std::map<int, int> held;

    Rig()
    {
        proc.setPlayHead (&head);
        proc.setRateAndBufferSizeDetails (rate, 512);
        proc.prepareToPlay (rate, 512);
    }

    std::vector<Out> run (int numSamples, juce::MidiBuffer midi = {}, bool bypassed = false)
    {
        juce::AudioBuffer<float> audio (0, numSamples);
        if (bypassed) proc.processBlockBypassed (audio, midi);
        else          proc.processBlock (audio, midi);
        std::vector<Out> v;
        for (const auto meta : midi)
        {
            v.push_back ({ clock + meta.samplePosition, meta.samplePosition, meta.getMessage() });
            const auto m = meta.getMessage();
            CHECK (meta.samplePosition >= 0 && meta.samplePosition < juce::jmax (1, numSamples), "position %d of %d", meta.samplePosition, numSamples);
            if (m.getChannel() > 0 && (m.isNoteOn() || m.isNoteOff()))
            {
                int& n = held[m.getChannel() * 128 + m.getNoteNumber()];
                n += m.isNoteOn() ? 1 : -1;
                CHECK (n == 0 || n == 1, "note %d on channel %d counted %d", m.getNoteNumber(), m.getChannel(), n);
            }
        }
        clock += numSamples;
        if (head.playing)
        {
            const double before = head.ppq;
            head.ppq += numSamples * head.bpm / 60.0 / rate;
            if (head.looping && before < head.loopEnd && head.ppq >= head.loopEnd - 1.0e-9)
                head.ppq = head.loopStart + juce::jmax (0.0, head.ppq - head.loopEnd);
        }
        return v;
    }

    std::vector<Out> play (long long samples, int block = 512)
    {
        std::vector<Out> all;
        head.playing = true;
        while (samples > 0)
        {
            const int n = (int) juce::jmin<long long> (samples, block);
            const auto v = run (n);
            all.insert (all.end(), v.begin(), v.end());
            samples -= n;
        }
        return all;
    }

    int sounding() const { int n = 0; for (auto& h : held) n += h.second; return n; }
};

static std::vector<Out> noteOns (const std::vector<Out>& v)
{
    std::vector<Out> r;
    for (auto& o : v) if (o.m.isNoteOn()) r.push_back (o);
    return r;
}

// ------------------------------------------------------------------------------------------------ 1. control list

static juce::StringArray dumpLayout (Processor& proc)
{
    juce::StringArray lines;
    int i = 0;
    for (auto* p : allParams (proc))
    {
        const auto& r = p->getNormalisableRange();
        juce::String line;
        line << i++ << " " << p->paramID << " v" << p->getVersionHint() << " | " << p->getName (100)
             << " | range " << juce::String (r.start, 4) << ".." << juce::String (r.end, 4) << " step " << juce::String (r.interval, 4)
             << " | default " << juce::String (p->convertFrom0to1 (p->getDefaultValue()), 4);
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p)) line << " | choices " << c->choices.joinIntoString (";");
        lines.add (line);
    }
    return lines;
}

static const char* const kVersions[] = { "0.1.0" };    // every version that shipped a golden list and state

// The value every control gets in a golden project: away from its default.
static int goldenValue (juce::RangedAudioParameter* p, int i)
{
    const int n = steps (p), start = juce::roundToInt (p->getNormalisableRange().start);
    const int def = juce::roundToInt (p->convertFrom0to1 (p->getDefaultValue())) - start;
    int v = (i * 7 + 3) % n;
    if (v == def) v = (v + 1) % n;
    return start + v;
}

static void testControlList (const juce::File& dir, bool writeGolden)
{
    Processor proc;
    const auto now = dumpLayout (proc);
    const auto params = allParams (proc);
    if (writeGolden)
    {   // writes the golden files of THIS version only, and never overwrites a version that already shipped
        const juce::String version (JucePlugin_VersionString);
        const auto golden = dir.getChildFile ("layout-" + version + ".txt"), state = dir.getChildFile ("state-" + version + ".xml");
        if (golden.existsAsFile() || state.existsAsFile()) { std::printf ("golden files for %s already exist: not touched\n", version.toRawUTF8()); return; }
        dir.createDirectory();
        golden.replaceWithText (now.joinIntoString ("\n") + "\n", false, false, "\n");
        for (int i = 0; i < (int) params.size(); ++i) set (proc, params[(size_t) i]->paramID.toRawUTF8(), goldenValue (params[(size_t) i], i));
        proc.setZoom (3);
        juce::MemoryBlock mb;
        proc.getStateInformation (mb);
        const auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        state.replaceWithText (xml->toString(), false, false, "\n");
        std::printf ("wrote %s (%d controls) and %s\n", golden.getFullPathName().toRawUTF8(), now.size(), state.getFullPathName().toRawUTF8());
        return;
    }
    CHECK (now.size() == 21, "%d controls", now.size());
    for (const char* version : kVersions)
    {
        juce::StringArray old;
        old.addLines (dir.getChildFile (juce::String ("layout-") + version + ".txt").loadFileAsString());
        old.removeEmptyStrings();
        CHECK (old.size() > 0, "golden list %s readable", version);
        // later versions may add controls at the end only
        CHECK (now.size() >= old.size(), "controls removed since %s", version);
        for (int i = 0; i < old.size() && i < now.size(); ++i)
            CHECK (now[i] == old[i], "control %d changed since %s: %s", i, version, now[i].toRawUTF8());

        const auto xml = juce::parseXML (dir.getChildFile (juce::String ("state-") + version + ".xml"));
        CHECK (xml != nullptr, "golden state %s readable", version);
        if (xml == nullptr) continue;
        CHECK (xml->getStringAttribute ("pluginVersion") == version, "golden state is from %s", version);
        Processor fresh;
        juce::MemoryBlock mb;
        juce::AudioProcessor::copyXmlToBinary (*xml, mb);
        fresh.setStateInformation (mb.getData(), (int) mb.getSize());
        const auto loaded = allParams (fresh);
        int same = 0;
        for (int i = 0; i < old.size() && i < (int) loaded.size(); ++i)
            same += get (loaded[(size_t) i]) == goldenValue (loaded[(size_t) i], i) ? 1 : 0;
        CHECK (same == old.size(), "project saved by %s: %d of %d controls as saved", version, same, old.size());
        CHECK (fresh.getZoom() == 3, "project saved by %s: window size", version);
    }
}

// ------------------------------------------------------------------------------------------------ 2. flags, 3. MIDI path

static void testFlags()
{
    Processor proc;
    CHECK (proc.isMidiEffect() && proc.acceptsMidi() && proc.producesMidi(), "MIDI effect");
    CHECK (proc.getTotalNumInputChannels() == 0 && proc.getTotalNumOutputChannels() == 0, "no audio buses");
    CHECK (proc.getLatencySamples() == 0 && std::abs (proc.getTailLengthSeconds()) < 1.0e-9, "no latency, no tail");
    CHECK (juce::String (proc.getName()) == "TrigMatrix", "name");
}

static void testMidiPath()
{
    const long long bar = 96000;
    {   // the defaults, and the same notes as the engine alone
        Rig rig;
        const auto ons = noteOns (rig.play (bar * 2));
        CHECK (ons.size() > 20, "%zu notes in two bars", ons.size());
        std::set<int> pitches;
        for (auto& o : ons) { pitches.insert (o.m.getNoteNumber()); CHECK (o.m.getChannel() == 9, "channel %d", o.m.getChannel()); }
        CHECK (pitches == (std::set<int> { 36, 38, 42 }), "kick, snare, hat");

        struct Count final : trig::Sink
        {
            std::multiset<std::pair<long long, int>> ons;
            long long at = 0;
            void note (int offset, bool on, int, int pitch, int) override { if (on) ons.insert ({ at + offset, pitch }); }
        } alone;
        trig::Engine engine;
        for (long long pos = 0; pos < bar * 2; pos += 512)
        {
            trig::Block b;
            b.playing = b.havePosition = true; b.sampleRate = 48000.0; b.bpm = 120.0;
            b.numSamples = (int) juce::jmin<long long> (512, bar * 2 - pos);
            b.ppq = (double) pos / 24000.0;
            alone.at = pos;
            engine.process (trig::Settings(), b, alone);
        }
        std::multiset<std::pair<long long, int>> got;
        for (auto& o : ons) got.insert ({ o.sample, o.m.getNoteNumber() });
        CHECK (got == alone.ons, "the plugin plays exactly what the engine plays (%zu, %zu)", got.size(), alone.ons.size());
        CHECK (param (rig.proc, TmParams::channel)->getCurrentValueAsText() == "9", "channel text");
    }
    {   // everything that comes in goes out unchanged, at its position, playing or stopped or bypassed
        for (int mode = 0; mode < 3; ++mode)
        {
            Rig rig;
            rig.head.playing = mode != 1;
            juce::MidiBuffer in;
            in.addEvent (juce::MidiMessage::noteOn (3, 61, (juce::uint8) 77), 5);
            in.addEvent (juce::MidiMessage::controllerEvent (2, 74, 33), 40);
            in.addEvent (juce::MidiMessage::pitchWheel (1, 12000), 40);
            in.addEvent (juce::MidiMessage::programChange (16, 4), 100);
            const juce::uint8 sysex[] = { 0x7d, 1, 2, 3 };
            in.addEvent (juce::MidiMessage::createSysExMessage (sysex, 4), 200);
            in.addEvent (juce::MidiMessage::noteOff (3, 61), 300);
            const auto out = rig.run (512, in, mode == 2);
            for (const auto meta : in)
            {
                bool found = false;
                for (auto& o : out)
                    found = found || (o.pos == meta.samplePosition && o.m.getRawDataSize() == meta.numBytes
                                      && std::memcmp (o.m.getRawData(), meta.data, (size_t) meta.numBytes) == 0);
                CHECK (found, "mode %d: an incoming message at %d is missing or changed", mode, meta.samplePosition);
            }
            if (mode != 0) CHECK ((int) out.size() == in.getNumEvents(), "mode %d: nothing added (%zu)", mode, out.size());
        }
    }
    // stop, bypass, reset, prepare, release, All Notes Off, All Sound Off while notes sound
    for (int way = 0; way < 7; ++way)
    {
        Rig rig;
        for (int i = 0; i < 3; ++i) set (rig.proc, TmParams::densityIds[i], 255);
        rig.play (12000 + 100, 100);
        CHECK (rig.sounding() > 0, "something sounding (way %d)", way);
        juce::MidiBuffer in;
        if (way == 0) rig.head.playing = false;
        if (way == 2) rig.proc.reset();
        if (way == 3) rig.proc.prepareToPlay (48000.0, 512);
        if (way == 4) rig.proc.releaseResources();
        if (way == 5) in.addEvent (juce::MidiMessage::allNotesOff (9), 0);
        if (way == 6) in.addEvent (juce::MidiMessage::allSoundOff (9), 0);
        const auto out = rig.run (64, in, way == 1);
        int offs = 0;
        for (auto& o : out) offs += o.m.isNoteOff() ? 1 : 0;
        CHECK (offs > 0 && rig.sounding() == 0, "way %d: %d note-offs, %d still sounding", way, offs, rig.sounding());
    }
}

// ------------------------------------------------------------------------------------------------ 4. fuzz

static void testFuzz (unsigned seed)
{
    std::mt19937 rng (seed);
    auto pick = [&rng] (int lo, int hi) { return lo + (int) (rng() % (unsigned) (hi - lo + 1)); };
    int blocks = 0;
    long long notes = 0;
    for (int run = 0; run < 60; ++run)
    {
        Rig rig;
        const auto params = allParams (rig.proc);
        rig.head.playing = true;
        for (int block = 0; block < 500; ++block, ++blocks)
        {
            if (pick (0, 2) == 0)
                for (int k = pick (1, 6); k > 0; --k)
                    params[(size_t) pick (0, (int) params.size() - 1)]->setValueNotifyingHost ((float) pick (0, 1000) / 1000.0f);
            if (pick (0, 40) == 0) rig.head.playing = ! rig.head.playing;
            if (pick (0, 40) == 0) rig.head.ppq = pick (-16, 200) * 0.25;
            if (pick (0, 40) == 0) rig.head.bpm = pick (20, 400);
            if (pick (0, 40) == 0) { rig.head.looping = ! rig.head.looping; rig.head.loopStart = pick (0, 16) * 0.5; rig.head.loopEnd = rig.head.loopStart + pick (1, 16) * 0.25; }
            if (pick (0, 200) == 0) rig.proc.reset();
            juce::MidiBuffer in;
            if (pick (0, 100) == 0) in.addEvent (juce::MidiMessage::allNotesOff (pick (1, 16)), 0);
            const int n = pick (0, 20) == 0 ? pick (0, 2) : pick (1, 4096);
            const auto out = rig.run (n, in, pick (0, 60) == 0);
            notes += (long long) noteOns (out).size();
        }
        rig.head.playing = false;
        rig.run (512);
        CHECK (rig.sounding() == 0, "run %d: %d notes stuck", run, rig.sounding());
    }
    CHECK (notes > 10000, "the fuzz played %lld notes", notes);
    std::printf ("stuck-note fuzz (seed %u): %d blocks, %lld notes, none stuck\n", seed, blocks, notes);
}

// ------------------------------------------------------------------------------------------------ 5. state

static void testState()
{
    Rig a, b;
    const auto params = allParams (a.proc);
    for (int i = 0; i < (int) params.size(); ++i) set (a.proc, params[(size_t) i]->paramID.toRawUTF8(), goldenValue (params[(size_t) i], i + 5));
    set (a.proc, TmParams::seed, 4321);
    set (a.proc, TmParams::randomness, 255);
    set (a.proc, TmParams::densityIds[0], 200);
    a.proc.setZoom (4);
    juce::MemoryBlock mb;
    a.proc.getStateInformation (mb);
    b.proc.setStateInformation (mb.getData(), (int) mb.getSize());
    const auto other = allParams (b.proc);
    for (int i = 0; i < (int) params.size(); ++i)
        CHECK (get (params[(size_t) i]) == get (other[(size_t) i]), "%s after reload", params[(size_t) i]->paramID.toRawUTF8());
    CHECK (b.proc.getZoom() == 4 && get (param (b.proc, TmParams::seed)) == 4321, "seed and size saved");
    const auto x = noteOns (a.play (96000 * 4)), y = noteOns (b.play (96000 * 4));
    bool same = x.size() == y.size();
    for (size_t i = 0; same && i < x.size(); ++i)
        same = x[i].sample == y[i].sample && x[i].m.getNoteNumber() == y[i].m.getNoteNumber() && x[i].m.getVelocity() == y[i].m.getVelocity();
    CHECK (same && ! x.empty(), "a reloaded project plays the same notes (%zu, %zu)", x.size(), y.size());

    // text the host shows, and typed back
    Processor p;
    CHECK (param (p, TmParams::swing)->getText (0.0f, 32) == "50 : 50" && param (p, TmParams::swing)->getText (1.0f, 32) == "66 : 34",
           "swing text %s .. %s", param (p, TmParams::swing)->getText (0.0f, 32).toRawUTF8(), param (p, TmParams::swing)->getText (1.0f, 32).toRawUTF8());
    CHECK (TmParams::noteName (36) == "C1 (36)" && TmParams::noteName (38) == "D1 (38)" && TmParams::noteName (42) == "F#1 (42)", "note names");
    CHECK (TmParams::percentText (128) == "50%" && TmParams::percentText (255) == "100%" && TmParams::percentText (0) == "0%", "percent");
    for (const char* id : { TmParams::swing, TmParams::mapX, TmParams::noteIds[0] })
        for (int i = 0; i <= 20; ++i)
        {
            auto* prm = param (p, id);
            const auto shown = prm->getText ((float) i / 20.0f, 32);
            const auto back = prm->getText (prm->getValueForText (shown), 32);
            CHECK (back == shown, "%s: \"%s\" typed back gives \"%s\"", id, shown.toRawUTF8(), back.toRawUTF8());
        }
}

// ------------------------------------------------------------------------------------------------ 6. the panel

struct Shown
{
    Rig rig;
    std::unique_ptr<juce::AudioProcessorEditor> ed;
    TrigMatrixAudioProcessorEditor* editor = nullptr;
    TrigMatrixPanel* panel = nullptr;
    void open()
    {
        ed.reset (rig.proc.createEditorAndMakeActive());
        editor = dynamic_cast<TrigMatrixAudioProcessorEditor*> (ed.get());
        panel = &editor->getPanel();
        panel->refreshNow();
    }
    ~Shown() { if (ed != nullptr) rig.proc.editorBeingDeleted (ed.get()); }
};

// The states the pictures and the text check go through.
static const char* const kScenes[] = { "1-drums-stopped", "2-drums-playing", "3-drums-random-common", "4-euclidean-playing",
                                       "5-euclidean-stopped", "6-all-full", "7-length-32-count-in" };
static void arrange (Shown& s, int scene)
{
    auto& p = s.rig.proc;
    if (scene == 2) { set (p, TmParams::randomness, 255); set (p, TmParams::accents, 1); set (p, TmParams::swing, 100);
                      set (p, TmParams::seed, 9999); set (p, TmParams::cycle, 1); set (p, TmParams::mapX, 255); set (p, TmParams::mapY, 0); }
    if (scene == 3 || scene == 4) set (p, TmParams::mode, 1);
    if (scene == 5)
    {
        for (int i = 0; i < 3; ++i) { set (p, TmParams::densityIds[i], 255); set (p, TmParams::noteIds[i], 126); }
        set (p, TmParams::mapX, 255); set (p, TmParams::mapY, 255); set (p, TmParams::channel, 16);
        set (p, TmParams::velocity, 127); set (p, TmParams::accentVelocity, 127); set (p, TmParams::resolution, 0);
    }
    if (scene == 6)
    {
        set (p, TmParams::mode, 1);
        for (int i = 0; i < 3; ++i) { set (p, TmParams::lengthIds[i], 32); set (p, TmParams::densityIds[i], 255); }
    }
    if (scene == 1 || scene == 2 || scene == 3) s.rig.play (96000 * 2 + 9000);
    if (scene == 5) { s.rig.head.ppq = 4000.0; s.rig.head.bpm = 990.0; s.rig.play (4096); }
    if (scene == 6) { s.rig.head.ppq = -4.0; s.rig.play (12000); }
}

// Every text on the panel with the box it covers.
static std::vector<TmStyle::TextBox> collectTexts (TrigMatrixPanel& panel)
{
    std::vector<TmStyle::TextBox> texts;
    juce::Image img (juce::Image::ARGB, TrigMatrixPanel::W, TrigMatrixPanel::H, true);
    TmStyle::textLog = &texts;
    {
        juce::Graphics g (img);
        panel.getBackdrop().paint (g);
        for (auto* c : panel.getChildren())
            if (c != &panel.getBackdrop())
            {
                juce::Graphics::ScopedSaveState save (g);
                g.setOrigin (c->getPosition());
                c->paint (g);
            }
        panel.paintOverChildren (g);
    }
    TmStyle::textLog = nullptr;
    return texts;
}

static void testPanel()
{
    using namespace TmStyle;
    {
        Shown s;
        s.open();
        CHECK (s.ed->getWidth() == TrigMatrixPanel::W && s.ed->getHeight() == TrigMatrixPanel::H, "design size %dx%d", s.ed->getWidth(), s.ed->getHeight());
        // every size in the Zoom menu
        for (int z = 0; z < Processor::kNumZooms; ++z)
        {
            s.panel->getZoomMenu().setSelectedId (z + 1, juce::sendNotificationSync);
            CHECK (s.ed->getWidth() == juce::roundToInt (900.0f * Processor::kZooms[z]) && s.rig.proc.getZoom() == z, "zoom %d: %d wide", z, s.ed->getWidth());
        }
        // a project with another size, loaded while the window is open
        s.rig.proc.setZoom (0);
        s.panel->refreshNow();
        CHECK (s.ed->getWidth() == 675, "the window follows a loaded size: %d", s.ed->getWidth());
    }

    // ---- the title: measured, and in the drawn pixels at every size
    const float tw = titleWidth();
    CHECK (tw > 150.0f && tw <= titleRight - titleLeft, "title width %.1f fits %.0f", tw, titleRight - titleLeft);
    std::printf ("title \"TRIGMATRIX\": %.1f of %.0f panel units\n", tw, titleRight - titleLeft);
    for (int z = 0; z < Processor::kNumZooms; ++z)
    {
        Shown s;
        s.rig.proc.setZoom (z);
        s.open();
        const float k = Processor::kZooms[z];
        const auto img = s.ed->createComponentSnapshot (s.ed->getLocalBounds(), true, 1.0f);
        int spill = 0, inside = 0;
        for (int y = (int) (10 * k); y < (int) (40 * k); ++y)
        {
            for (int x = (int) std::ceil (titleLeft * k); x < (int) (titleRight * k); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++inside;
            for (int x = (int) std::ceil ((ornamentLeftEnd + 1.5f) * k); x < (int) ((titleLeft - 0.5f) * k); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
            for (int x = (int) std::ceil ((titleRight + 0.5f) * k); x < (int) ((ornamentRightStart - 1.5f) * k); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
        }
        CHECK (inside > 60 && spill == 0, "size %.0f%%: title drawn inside its area (%d lit inside, %d outside)", k * 100.0f, inside, spill);
    }

    // ---- no controls overlap
    {
        Shown s;
        s.open();
        std::vector<juce::Component*> controls;
        for (auto* c : s.panel->getChildren())
            if (c != &s.panel->getBackdrop()) controls.push_back (c);
        CHECK (controls.size() == 23, "%zu controls on the panel", controls.size());
        for (size_t i = 0; i < controls.size(); ++i)
        {
            CHECK (juce::Rectangle<int> (0, 0, 900, 604).contains (controls[i]->getBounds()), "control inside the panel");
            for (size_t j = i + 1; j < controls.size(); ++j)
                CHECK (! controls[i]->getBounds().intersects (controls[j]->getBounds()), "controls %s and %s overlap",
                       controls[i]->getComponentID().toRawUTF8(), controls[j]->getComponentID().toRawUTF8());
        }
        // every control of the list is on the panel
        for (auto* p : allParams (s.rig.proc))
        {
            bool found = false;
            for (auto* c : controls) found = found || c->getComponentID() == p->paramID;
            CHECK (found, "%s has no control on the panel", p->paramID.toRawUTF8());
        }
    }

    // ---- texts, in every scene
    for (int scene = 0; scene < (int) juce::numElementsInArray (kScenes); ++scene)
    {
        Shown s;
        arrange (s, scene);
        s.open();
        const auto texts = collectTexts (*s.panel);
        CHECK (texts.size() > 60, "%s: %zu texts", kScenes[scene], texts.size());
        for (size_t i = 0; i < texts.size(); ++i)
        {
            const auto& a = texts[i];
            CHECK (juce::Rectangle<float> (2.0f, 2.0f, 896.0f, 600.0f).contains (a.box), "%s: \"%s\" leaves the panel", kScenes[scene], a.text.toRawUTF8());
            for (size_t j = i + 1; j < texts.size(); ++j)
                CHECK (! a.box.reduced (0.0f, 0.4f).intersects (texts[j].box.reduced (0.0f, 0.4f)), "%s: \"%s\" touches \"%s\"",
                       kScenes[scene], a.text.toRawUTF8(), texts[j].text.toRawUTF8());
            if (! a.inControl)
                for (auto* c : s.panel->getChildren())
                    if (c != &s.panel->getBackdrop())
                        CHECK (! c->getBounds().toFloat().intersects (a.box), "%s: \"%s\" runs into the control %s",
                               kScenes[scene], a.text.toRawUTF8(), c->getComponentID().toRawUTF8());
        }
        // menu and pill texts inside their controls
        for (auto* c : s.panel->getChildren())
        {
            if (auto* box = dynamic_cast<juce::ComboBox*> (c))
                for (int i = 0; i < box->getNumItems(); ++i)
                    CHECK (widthOf (box->getItemText (i), TmLookAndFeel::comboFont()) <= TmLookAndFeel::comboRoom (box->getWidth()),
                           "menu entry \"%s\" too wide", box->getItemText (i).toRawUTF8());
            if (auto* pill = dynamic_cast<TmPill*> (c))
                for (int i = 0; i < pill->getLabels().size(); ++i)
                    CHECK (widthOf (pill->getLabels()[i], TmPill::labelFont()) + 22.0f <= pill->widthOfChoice (i),
                           "pill choice \"%s\" too wide", pill->getLabels()[i].toRawUTF8());
        }
    }

    // ---- the lanes show what plays: follow two bars in both modes and compare each note-on with its cell
    for (int variant = 0; variant < 6; ++variant)
    {
        Shown s;
        auto& p = s.rig.proc;
        set (p, TmParams::mode, variant % 2);
        set (p, TmParams::accents, (variant / 2) % 2);
        set (p, TmParams::randomness, variant >= 4 ? 220 : 0);
        s.open();
        s.rig.head.playing = true;
        int compared = 0, wrong = 0;
        for (int block = 0; block < 800; ++block)
        {
            const auto out = s.rig.run (256);
            s.panel->refreshNow();
            const auto ons = noteOns (out);
            if (ons.empty()) continue;
            for (int part = 0; part < 3; ++part)
            {
                const int note = get (param (p, TmParams::noteIds[part]));
                const juce::MidiMessage* on = nullptr;
                for (auto& o : ons) if (o.m.getNoteNumber() == note) on = &o.m;
                const int cell = s.panel->playingCell (part);
                const auto shown = cell >= 0 ? s.panel->cellAt (part, cell) : TrigMatrixPanel::Cell::none;
                const auto want = on == nullptr ? TrigMatrixPanel::Cell::rest
                                  : on->getVelocity() == 120 ? TrigMatrixPanel::Cell::accent : TrigMatrixPanel::Cell::hit;
                ++compared;
                wrong += shown != want ? 1 : 0;
            }
        }
        CHECK (compared > 20 && wrong == 0, "variant %d: %d of %d cells under the play head differ from what played", variant, wrong, compared);
    }

    // ---- drawing cost: the fixed artwork is a stored picture; only the live areas are redrawn when something changes
    for (float scale : { 1.0f, 2.0f })
    {
        Shown s;
        s.rig.proc.setZoom (scale > 1.5f ? 4 : 1);
        s.rig.play (48000);
        s.open();
        juce::Image img (juce::Image::ARGB, s.ed->getWidth(), s.ed->getHeight(), true);
        // Times one redraw. With an empty list the whole panel is drawn; otherwise each changed rectangle is redrawn
        // by itself and the times are added up.
        auto timeIt = [&] (const std::vector<juce::Rectangle<int>>& areas, int n)
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i)
            {
                if (areas.empty())
                {
                    juce::Graphics g (img);
                    s.ed->paintEntireComponent (g, true);
                }
                for (const auto& a : areas)
                {
                    juce::Graphics g (img);
                    g.reduceClipRegion (a.toFloat().transformedBy (juce::AffineTransform::scale (scale)).getSmallestIntegerContainer());
                    s.ed->paintEntireComponent (g, true);
                }
            }
            return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / n;
        };
        std::vector<juce::Rectangle<int>> everything, usual;
        for (const auto& a : TrigMatrixPanel::liveAreas()) everything.push_back (a);
        // the usual update while Logic plays: the clock, and the play head moving on in each lane
        usual.push_back (TrigMatrixPanel::liveAreas()[9]);
        for (int part = 0; part < 3; ++part)
        {
            usual.push_back (TrigMatrixPanel::cellArea (part, 12));
            usual.push_back (TrigMatrixPanel::cellArea (part, 13));
        }
        auto& backdrop = s.panel->getBackdrop();
        backdrop.setBufferedToImage (false);
        timeIt ({}, 3);
        const double whole = timeIt ({}, 20);
        backdrop.setBufferedToImage (true);
        timeIt (everything, 3);
        const double most = timeIt (everything, 60);
        const double tick = timeIt (usual, 60);
        std::printf ("::notice title=panel drawing::size %.0f%%: usual update %.2f ms, every live part %.2f ms, whole panel %.2f ms\n",
                     scale * 100.0f, tick, most, whole);
        CHECK (tick < 0.35 * whole, "size %.0f%%: the usual update (%.2f ms) is much lighter than the whole panel (%.2f ms)", scale * 100.0f, tick, whole);
        CHECK (most < 0.8 * whole, "size %.0f%%: every live part (%.2f ms) is lighter than the whole panel (%.2f ms)", scale * 100.0f, most, whole);
        CHECK (tick < 8.0, "size %.0f%%: the usual update takes %.2f ms (limit 8 ms)", scale * 100.0f, tick);
    }
}

static void writeSnapshots (const juce::File& dir)
{
    dir.createDirectory();
    auto write = [&] (Shown& s, const juce::String& name)
    {
        const auto image = s.ed->createComponentSnapshot (s.ed->getLocalBounds(), true, 1.0f);
        juce::PNGImageFormat png;
        juce::FileOutputStream os (dir.getChildFile (name));
        os.setPosition (0); os.truncate();
        png.writeImageToStream (image, os);
        std::printf ("wrote %s\n", dir.getChildFile (name).getFullPathName().toRawUTF8());
    };
    for (int scene = 0; scene < (int) juce::numElementsInArray (kScenes); ++scene)
    {
        Shown s;
        arrange (s, scene);
        s.rig.proc.setZoom (3);
        s.open();
        write (s, juce::String ("panel-") + kScenes[scene] + ".png");
    }
    for (int z : { 0, 1, 4 })
    {
        Shown s;
        arrange (s, 1);
        s.rig.proc.setZoom (z);
        s.open();
        write (s, "panel-size-" + juce::String (juce::roundToInt (Processor::kZooms[z] * 100.0f)) + ".png");
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    bool writeGolden = false;
    juce::File goldenDir (TRIGMATRIX_GOLDEN_DIR);
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String (argv[i]) == "--write-golden") writeGolden = true;
        if (juce::String (argv[i]) == "--snapshot" && i + 1 < argc)
        {
            writeSnapshots (juce::File::getCurrentWorkingDirectory().getChildFile (argv[i + 1]));
            return 0;
        }
    }
    testControlList (goldenDir, writeGolden);
    if (writeGolden) return 0;
    testFlags();
    testMidiPath();
    testFuzz (777);
    testFuzz (4242);
    testState();
    testPanel();
    std::printf ("plugin checks: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
