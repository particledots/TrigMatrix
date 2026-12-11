// The TrigMatrix plugin: an AU MIDI effect (type aumi) for Logic's MIDI FX slot. No audio.
// The wrapper hands the engine the song position and the control values; the engine hands drum notes back.
// Whatever arrives on the MIDI input is passed on unchanged.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <trig/Engine.h>
#include <atomic>

// What the panel shows (written by the audio thread, read by the panel).
struct TrigMatrixDisplay
{
    std::atomic<uint32_t> seq { 0 };        // odd while being written
    std::atomic<int> running { 0 }, step { 0 }, otherMetre { 0 };
    std::atomic<int> lift[3] {};            // the random lift of each part in the current pattern
    std::atomic<int> bpm10 { 1200 };        // tempo x 10

    struct Snapshot
    {
        int running = 0, step = 0, otherMetre = 0, lift[3] = { 0, 0, 0 }, bpm10 = 1200;
        bool operator== (const Snapshot& o) const
        {
            return running == o.running && step == o.step && otherMetre == o.otherMetre && bpm10 == o.bpm10
                   && lift[0] == o.lift[0] && lift[1] == o.lift[1] && lift[2] == o.lift[2];
        }
    };
    bool read (Snapshot& s) const;          // false if it was being written (try again next frame)
    void write (const Snapshot& s);
};

class TrigMatrixAudioProcessor final : public juce::AudioProcessor
{
public:
    TrigMatrixAudioProcessor();
    ~TrigMatrixAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "TrigMatrix"; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return true; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getValueTreeState() { return apvts; }
    TrigMatrixDisplay& getDisplay() { return display; }

    // The panel's zoom (saved with the project). Index into kZooms.
    static constexpr int kNumZooms = 5;
    static constexpr float kZooms[kNumZooms] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
    static constexpr int kDefaultZoom = 1;
    int getZoom() const { return zoom.load(); }
    void setZoom (int z) { zoom = juce::jlimit (0, kNumZooms - 1, z); }

private:
    juce::AudioProcessorValueTreeState apvts;
    trig::Engine engine;                    // used by the audio thread only
    juce::MidiBuffer out;
    std::atomic<bool> pendingReset { false };
    std::atomic<int> zoom { kDefaultZoom };
    double sampleRate = 48000.0;
    double lastBpm = 120.0;
    TrigMatrixDisplay display;

    void process (juce::MidiBuffer& midi, int numSamples, bool bypassed);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TrigMatrixAudioProcessor)
};
