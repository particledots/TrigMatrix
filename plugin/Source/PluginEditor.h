// The TrigMatrix panel in the gold "sections" look of Anamnesis 0.3.1 (draft approved 2026-12-10). Laid out at
// 900 x 604 units and scaled to the window by the Zoom menu (75% to 200%).
//
// Drawing is split in two so the panel stays light to draw:
//   - the fixed artwork (frames, titles, labels, knob arcs, flow lines) is a child component drawn once into a stored
//     picture (again only when the window is opened or zoomed, the Mode changes, or Randomness leaves or reaches 0);
//   - 30 times a second only what has changed is redrawn: the map point, the step lamps, the clock and the values.

#pragma once

#include "PluginProcessor.h"
#include "Controls.h"
#include <juce_gui_basics/juce_gui_basics.h>

class TrigMatrixPanel final : public juce::Component, private juce::Timer
{
public:
    static constexpr int W = TmStyle::panelW, H = TmStyle::panelH;
    explicit TrigMatrixPanel (TrigMatrixAudioProcessor&);
    ~TrigMatrixPanel() override;
    void paintOverChildren (juce::Graphics&) override;

    std::function<void (int)> onZoomChosen;
    juce::ComboBox& getZoomMenu() { return zoomMenu; }

    // One cell of a step lane.
    enum class Cell { none, rest, hit, accent };
    // What lane `part` shows in cell i (0..31), the cell under the play head (-1 if none), and the hits in the lane.
    Cell cellAt (int part, int i) const;
    int playingCell (int part) const;
    int hitsInLane (int part) const;
    juce::String clockText() const;
    juce::String valueText (const char* paramId) const;

    // For the check program.
    juce::Component& getBackdrop() { return backdrop; }
    static juce::Array<juce::Rectangle<int>> liveAreas();
    static juce::Rectangle<int> cellArea (int part, int cell);       // one step lamp and its play-head box
    void refreshNow() { timerCallback(); }
    static juce::Rectangle<float> mapSquare() { return { 54.0f, 108.0f, 140.0f, 140.0f }; }

private:
    struct Backdrop : public juce::Component
    {
        explicit Backdrop (TrigMatrixPanel& p) : owner (p) {}
        void paint (juce::Graphics& g) override { owner.paintBackdrop (g); }
        TrigMatrixPanel& owner;
    };

    // Everything the live drawing shows; compared 30 times a second.
    struct State
    {
        trig::Settings s;
        TrigMatrixDisplay::Snapshot d;
    };

    TrigMatrixAudioProcessor& proc;
    juce::AudioProcessorValueTreeState& apvts;
    TmLookAndFeel lnf;
    Backdrop backdrop { *this };

    juce::ComboBox zoomMenu, noteBox[3], channelBox;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> boxAttachments;
    std::vector<std::unique_ptr<TmKnob>> knobs;
    std::vector<std::unique_ptr<TmPill>> pills;
    std::unique_ptr<TmSeedBox> seedBox;
    juce::TextButton newSeed { "NEW SEED" };

    State state;
    int dimKey = -1;
    int shownPlaying[3] = { -1, -1, -1 };      // the play-head cells as last asked to be drawn

    void timerCallback() override;
    void applyDimming();
    bool drums() const { return state.s.mode != trig::kModeEuclidean; }
    bool randomIdle() const { return ! drums() || state.s.randomness == 0; }
    void paintBackdrop (juce::Graphics&);
    TmKnob& knob (const char* id, int cx, int cy, int r);
    TmPill& pill (const char* id, juce::StringArray labels, juce::Rectangle<int>, std::vector<float> widths = {});
    void menu (juce::ComboBox&, const char* id, juce::Rectangle<int>);
};

class TrigMatrixAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit TrigMatrixAudioProcessorEditor (TrigMatrixAudioProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    TrigMatrixPanel& getPanel() { return panel; }
    void applyZoom (int zoomIndex);
private:
    TrigMatrixAudioProcessor& proc;
    TrigMatrixPanel panel;
};
