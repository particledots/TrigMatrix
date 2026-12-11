#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Parameters.h"

bool TrigMatrixDisplay::read (Snapshot& s) const
{
    const uint32_t a = seq.load (std::memory_order_acquire);
    if (a & 1u) return false;
    s.running = running.load(); s.step = step.load(); s.otherMetre = otherMetre.load(); s.bpm10 = bpm10.load();
    for (int i = 0; i < 3; ++i) s.lift[i] = lift[i].load();
    return seq.load (std::memory_order_acquire) == a;
}

void TrigMatrixDisplay::write (const Snapshot& s)
{
    seq.fetch_add (1, std::memory_order_acq_rel);
    running = s.running; step = s.step; otherMetre = s.otherMetre; bpm10 = s.bpm10;
    for (int i = 0; i < 3; ++i) lift[i] = s.lift[i];
    seq.fetch_add (1, std::memory_order_acq_rel);
}

TrigMatrixAudioProcessor::TrigMatrixAudioProcessor()
    : AudioProcessor (BusesProperties()),   // a MIDI effect: no audio buses
      apvts (*this, nullptr, "TrigMatrix", TmParams::createLayout())
{
}

bool TrigMatrixAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet().isDisabled() && layouts.getMainInputChannelSet().isDisabled();
}

// Logic may call these when it stops, resets or rebuilds the plugin. A MIDI effect cannot send MIDI from here, so
// the next block starts by switching off every note the plugin has sent.
void TrigMatrixAudioProcessor::prepareToPlay (double rate, int)
{
    sampleRate = rate;
    pendingReset = true;
    out.ensureSize (4096);
}
void TrigMatrixAudioProcessor::releaseResources() { pendingReset = true; }
void TrigMatrixAudioProcessor::reset()            { pendingReset = true; }

void TrigMatrixAudioProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)          { process (m, b.getNumSamples(), false); }
void TrigMatrixAudioProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer& m)         { process (m, b.getNumSamples(), false); }
void TrigMatrixAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)  { process (m, b.getNumSamples(), true); }
void TrigMatrixAudioProcessor::processBlockBypassed (juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { process (m, b.getNumSamples(), true); }

namespace
{
    struct BufferSink final : trig::Sink
    {
        juce::MidiBuffer& buffer;
        int last;
        BufferSink (juce::MidiBuffer& b, int lastSample) : buffer (b), last (lastSample) {}
        void note (int offset, bool on, int channel, int pitch, int velocity) override
        {
            buffer.addEvent (on ? juce::MidiMessage::noteOn (channel, pitch, (juce::uint8) velocity)
                                : juce::MidiMessage::noteOff (channel, pitch),
                             juce::jlimit (0, last, offset));
        }
    };
}

// The whole MIDI path. Incoming events pass on unchanged, at their own positions; the drum notes are merged in.
// All Notes Off / All Sound Off from the host ends every note TrigMatrix has sent, and passes on.
void TrigMatrixAudioProcessor::process (juce::MidiBuffer& midi, int numSamples, bool bypassed)
{
    out.clear();
    const int last = juce::jmax (0, numSamples - 1);
    BufferSink sink (out, last);

    if (pendingReset.exchange (false))
        engine.reset();

    bool panic = false;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        panic = panic || m.isAllNotesOff() || m.isAllSoundOff();
    }

    TrigMatrixDisplay::Snapshot shown;
    if (bypassed)
    {
        engine.bypass (sink);
    }
    else
    {
        if (panic) engine.allNotesOff (sink);

        trig::Block block;
        block.numSamples = numSamples;
        block.sampleRate = sampleRate;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                block.playing = pos->getIsPlaying();
                if (auto bpm = pos->getBpm()) lastBpm = *bpm;
                if (auto ppq = pos->getPpqPosition()) { block.ppq = *ppq; block.havePosition = true; }
                if (auto loop = pos->getLoopPoints())
                {
                    block.looping = pos->getIsLooping();
                    block.loopStart = loop->ppqStart;
                    block.loopEnd = loop->ppqEnd;
                }
                if (auto sig = pos->getTimeSignature())
                    shown.otherMetre = sig->numerator * 4 != sig->denominator * 4 ? 1 : 0;
            }
        block.bpm = lastBpm;
        engine.process (TmParams::read (apvts), block, sink);
    }

    for (const auto meta : midi)
        out.addEvent (meta.getMessage(), juce::jlimit (0, last, meta.samplePosition));
    midi.swapWith (out);

    shown.running = ! bypassed && engine.running() ? 1 : 0;
    shown.bpm10 = juce::roundToInt (juce::jlimit (0.0, 9999.0, lastBpm) * 10.0);
    if (shown.running != 0)
    {
        shown.step = (int) juce::jlimit<long long> (-2000000000LL, 2000000000LL, engine.currentStep());
        for (int i = 0; i < 3; ++i) shown.lift[i] = engine.perturbation (i);
    }
    display.write (shown);
}

void TrigMatrixAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("zoom", zoom.load(), nullptr);
    if (auto xml = state.createXml())
    {
        xml->setAttribute ("pluginVersion", JucePlugin_VersionString);
        copyXmlToBinary (*xml, destData);
    }
}

void TrigMatrixAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            if (tree.hasProperty ("zoom")) setZoom ((int) tree["zoom"]);
            apvts.replaceState (tree);
        }
}

juce::AudioProcessorEditor* TrigMatrixAudioProcessor::createEditor() { return new TrigMatrixAudioProcessorEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TrigMatrixAudioProcessor(); }
