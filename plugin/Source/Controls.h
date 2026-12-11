// The panel's own controls: knobs, pill switches, the seed box, and the look of menus, buttons and pop-ups.
// The look and the knob are the ones of Anamnesis 0.3.1 / Continuo.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Style.h"

class TmLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TmLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return comboFont(); }
    juce::Font getPopupMenuFont() override { return TmStyle::font (13.0f); }

    // The closed menu's text: its font, and the room it has inside a menu of this width (panel units).
    static juce::Font comboFont() { return TmStyle::font (11.0f, false, 1.0f); }
    static float comboRoom (int boxWidth) { return (float) boxWidth - 14.0f - 6.0f; }
    static juce::Font buttonFont() { return TmStyle::font (11.0f, false, 1.2f); }
};

// A knob bound to one parameter: a black skirt with a cream cap and a dark pointer line. Its gold range arc is part of
// the panel's fixed artwork. The bounds are the arc's square, so the whole ring can be grabbed.
class TmKnob : public juce::Slider
{
public:
    TmKnob (juce::AudioProcessorValueTreeState&, const char* paramId);
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// A row of choices in a gold pill, bound to one parameter; the chosen one is lit by a blue lamp.
class TmPill : public juce::Component
{
public:
    TmPill (juce::RangedAudioParameter&, juce::StringArray labels, std::vector<float> widths = {});
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    const juce::StringArray& getLabels() const { return labels; }
    float widthOfChoice (int i) const;
    static juce::Font labelFont() { return TmStyle::font (11.0f, false, 1.2f); }

private:
    juce::StringArray labels;
    std::vector<float> widths;
    int selected = 0;
    juce::ParameterAttachment attachment;
};

// The Seed: drag up or down, turn the mouse wheel, or double-click and type a number.
class TmSeedBox : public juce::Component
{
public:
    explicit TmSeedBox (juce::RangedAudioParameter&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    int getValue() const { return value; }
    void setValue (int v);          // one complete change, as a click makes it

private:
    int value = 1, dragStart = 1;
    bool dragging = false;
    float wheel = 0.0f;
    std::unique_ptr<juce::TextEditor> editor;
    juce::ParameterAttachment attachment;
    void closeEditor (bool keep);
};
