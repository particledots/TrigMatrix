#include "PluginEditor.h"
#include "Parameters.h"

using namespace TmStyle;

namespace
{
    constexpr int kRowY[3] = { 128, 208, 288 };
    constexpr int kDensityX = 298, kLengthX = 848;
    const char* const kRowName[3] = { "BASS DRUM", "SNARE", "HI-HAT" };

    float stepX (int i) { return 350.0f + (float) i * 14.0f + 7.0f + (float) (i / 8) * 3.0f; }

    const juce::String& dot()  { static const juce::String s = juce::String::fromUTF8 ("  \xc2\xb7  "); return s; }
    const juce::String& dash() { static const juce::String s = juce::String::fromUTF8 ("\xe2\x80\x93"); return s; }

    void line (juce::Graphics& g, std::initializer_list<juce::Point<float>> pts, bool dotted = false)
    {
        std::vector<juce::Point<float>> v (pts);
        juce::Path p;
        p.startNewSubPath (v[0]);
        for (size_t i = 1; i < v.size(); ++i) p.lineTo (v[i]);
        const juce::PathStrokeType type (0.9f);
        if (! dotted) { g.strokePath (p, type); return; }
        juce::Path d;
        const float dashes[2] = { 1.5f, 3.0f };
        type.createDashedStroke (d, p, dashes, 2);
        g.fillPath (d);
    }

    void node (juce::Graphics& g, float x, float y, float alpha = 1.0f)
    {
        g.setColour (panel());
        g.fillEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f);
        g.setColour (gold().withMultipliedAlpha (alpha));
        g.drawEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f, 1.0f);
    }

    void frame (juce::Graphics& g, float x, float y, float w, float h, const juce::String& title, bool centred = false)
    {
        g.setColour (gold());
        g.drawRoundedRectangle (x, y, w, h, 10.0f, 0.9f);
        const auto f = font (11.0f, false, 2.0f);
        const float tw = widthOf (title, f);
        const float tx = centred ? x + w * 0.5f - tw * 0.5f : x + 18.0f;
        g.setColour (panel());
        g.fillRect (tx - 6.0f, y - 5.0f, tw + 12.0f, 10.0f);
        textIn (g, title, f, tx, y + 4.0f, goldText(), juce::Justification::centredLeft);
    }

    // A knob's gold range arc (7:30 round to 4:30) with a dot at each end.
    void ring (juce::Graphics& g, float x, float y, float r, float alpha)
    {
        juce::Path arc;
        arc.addCentredArc (x, y, r, r, 0.0f, juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
        g.setColour (gold().withMultipliedAlpha (alpha));
        g.strokePath (arc, juce::PathStrokeType (0.9f));
        const float d = r * 0.70710678f;
        g.fillEllipse (x - d - 1.8f, y + d - 1.8f, 3.6f, 3.6f);
        g.fillEllipse (x + d - 1.8f, y + d - 1.8f, 3.6f, 3.6f);
    }

    // Centred text; left = starting at x; right = ending at x. y is the baseline.
    void label (juce::Graphics& g, const juce::String& s, float x, float y, juce::Colour c, float spacing,
                juce::Justification j = juce::Justification::centred, float size = 11.0f, bool medium = false)
    {
        textAt (g, s, x, y, c, size, j, medium, spacing);
    }
}

// ================================================================================================ panel

TrigMatrixPanel::TrigMatrixPanel (TrigMatrixAudioProcessor& p) : proc (p), apvts (p.getValueTreeState())
{
    setLookAndFeel (&lnf);
    using namespace TmParams;
    state.s = read (apvts);

    // The fixed artwork, drawn once into a stored picture
    backdrop.setBounds (0, 0, W, H);
    backdrop.setInterceptsMouseClicks (false, false);
    backdrop.setBufferedToImage (true);
    addAndMakeVisible (backdrop);

    // Header: Zoom
    for (int i = 0; i < TrigMatrixAudioProcessor::kNumZooms; ++i)
        zoomMenu.addItem (juce::String (juce::roundToInt (TrigMatrixAudioProcessor::kZooms[i] * 100.0f)) + "%", i + 1);
    zoomMenu.setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
    zoomMenu.setBounds (808, 16, 74, 20);
    zoomMenu.setName ("Zoom");
    zoomMenu.onChange = [this]
    {
        const int z = zoomMenu.getSelectedId() - 1;
        if (z >= 0 && onZoomChosen) onZoomChosen (z);
    };
    addAndMakeVisible (zoomMenu);

    pill (mode, { "DRUMS", "EUCLIDEAN" }, { 30, 72, 188, 22 }, { 78.0f, 110.0f });
    knob (mapX, 72, 292, 26);
    knob (mapY, 176, 292, 26);
    for (int i = 0; i < 3; ++i) knob (densityIds[i], kDensityX, kRowY[i], 26);
    for (int i = 0; i < 3; ++i) knob (lengthIds[i], kLengthX, kRowY[i], 26);

    pill (resolution, { "4", "8", "24" }, { 34, 494, 180, 22 });

    knob (randomness, 322, 424, 31);
    knob (swing, 454, 424, 31);
    seedBox = std::make_unique<TmSeedBox> (*apvts.getParameter (seed));
    seedBox->setBounds (322, 491, 66, 20);
    seedBox->setComponentID (seed);
    addAndMakeVisible (*seedBox);
    newSeed.setBounds (398, 491, 104, 20);
    newSeed.setComponentID ("newSeed");
    newSeed.onClick = [this]
    {
        int v = seedBox->getValue();
        while (v == seedBox->getValue()) v = 1 + juce::Random::getSystemRandom().nextInt (9999);
        seedBox->setValue (v);
    };
    addAndMakeVisible (newSeed);
    pill (cycle, { "EVOLVE", "REPEAT" }, { 332, 529, 170, 22 });

    for (int i = 0; i < 3; ++i) menu (noteBox[i], noteIds[i], { 640, 388 + 30 * i, 100, 20 });
    menu (channelBox, channel, { 640, 478, 100, 20 });
    knob (velocity, 782, 424, 26);
    knob (accentVelocity, 852, 424, 26);
    pill (accents, { "EACH PART", "COMMON" }, { 640, 529, 228, 22 });

    setSize (W, H);
    applyDimming();
    timerCallback();
    startTimerHz (30);
}

TrigMatrixPanel::~TrigMatrixPanel() { stopTimer(); setLookAndFeel (nullptr); }

TmKnob& TrigMatrixPanel::knob (const char* id, int cx, int cy, int r)
{
    knobs.push_back (std::make_unique<TmKnob> (apvts, id));
    auto& k = *knobs.back();
    k.setBounds (cx - r, cy - r, 2 * r, 2 * r);
    k.setComponentID (id);
    addAndMakeVisible (k);
    return k;
}

TmPill& TrigMatrixPanel::pill (const char* id, juce::StringArray labels, juce::Rectangle<int> r, std::vector<float> widths)
{
    pills.push_back (std::make_unique<TmPill> (*apvts.getParameter (id), std::move (labels), std::move (widths)));
    auto& s = *pills.back();
    s.setBounds (r);
    s.setComponentID (id);
    addAndMakeVisible (s);
    return s;
}

void TrigMatrixPanel::menu (juce::ComboBox& b, const char* id, juce::Rectangle<int> r)
{
    auto* p = apvts.getParameter (id);
    const auto range = p->getNormalisableRange();
    for (int v = juce::roundToInt (range.start), i = 1; v <= juce::roundToInt (range.end); ++v, ++i)
        b.addItem (juce::String (id) == TmParams::channel ? juce::String (v) : TmParams::noteName (v), i);
    boxAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, id, b));
    b.setBounds (r);
    b.setComponentID (id);
    addAndMakeVisible (b);
}

// ------------------------------------------------------------------------------------------------ what is shown

TrigMatrixPanel::Cell TrigMatrixPanel::cellAt (int part, int i) const
{
    const auto& s = state.s;
    if (drums())
    {
        if (i < 0 || i >= trig::kSteps) return Cell::none;
        if (s.resolution == trig::kRes4 && (i & 1) != 0) return Cell::rest;     // those steps are never played
        uint8_t lift[3];
        for (int k = 0; k < 3; ++k) lift[k] = (uint8_t) (state.d.running != 0 ? state.d.lift[k] : 0);
        const auto h = trig::drumHits (i, s.x, s.y, s.density, lift);
        if ((h.hit & (1 << part)) == 0) return Cell::rest;
        return (trig::accentedParts (h, s.accents) & (1 << part)) != 0 ? Cell::accent : Cell::hit;
    }
    const int length = s.length[part];
    if (i < 0 || i >= length) return Cell::none;
    if ((trig::euclideanPattern (length, s.density[part]) & (1u << i)) == 0) return Cell::rest;
    bool accent = i == 0;                                                       // the first step of the cycle
    // Common accents come from whichever part starts a cycle: true for the cell being played
    if (s.accents == trig::kAccentsCommon && i == playingCell (part))
        accent = trig::euclideanHits (trig::floorDiv (state.d.step, 2), s.length, s.density).accent != 0;
    return accent ? Cell::accent : Cell::hit;
}

int TrigMatrixPanel::playingCell (int part) const
{
    if (state.d.running == 0) return -1;
    if (drums()) return trig::floorMod (state.d.step, trig::kSteps);
    return trig::floorMod (trig::floorDiv (state.d.step, 2), state.s.length[part]);
}

int TrigMatrixPanel::hitsInLane (int part) const
{
    int n = 0;
    for (int i = 0; i < trig::kSteps; ++i)
    {
        const auto c = cellAt (part, i);
        n += c == Cell::hit || c == Cell::accent ? 1 : 0;
    }
    return n;
}

juce::String TrigMatrixPanel::clockText() const
{
    const juce::String bar = state.d.otherMetre != 0 ? "PATTERN " : "BAR ";    // a pattern is 4 quarter notes
    const juce::String what = drums() ? "STEP " : "1/16 NO. ";
    if (state.d.running == 0) return bar + dash() + dot() + what + dash();
    const long long n = state.d.step;
    return bar + juce::String (trig::floorDiv (n, trig::kSteps) + 1) + dot() + what
           + juce::String (drums() ? trig::floorMod (n, trig::kSteps) + 1 : trig::floorMod (trig::floorDiv (n, 2), 16) + 1);
}

juce::String TrigMatrixPanel::valueText (const char* id) const
{
    return apvts.getParameter (id)->getCurrentValueAsText();
}

// ------------------------------------------------------------------------------------------------ refreshing

juce::Array<juce::Rectangle<int>> TrigMatrixPanel::liveAreas()
{
    juce::Array<juce::Rectangle<int>> a;
    a.add ({ 42, 96, 164, 166 });                            // 0: the map's point and cross
    a.add ({ 40, 324, 170, 16 });                            // 1: X and Y values
    a.add ({ 344, 96, 470, 212 });                           // 2: the step lanes
    for (int i = 0; i < 3; ++i) a.add ({ 276, kRowY[i] + 28, 44, 14 });    // 3-5: density values
    for (int i = 0; i < 3; ++i) a.add ({ 826, kRowY[i] + 28, 44, 14 });    // 6-8: length values
    a.add ({ 24, 386, 200, 68 });                            // 9: the clock
    a.add ({ 290, 470, 200, 14 });                           // 10: Randomness and Swing values
    a.add ({ 760, 466, 114, 14 });                           // 11: velocity values
    return a;
}

juce::Rectangle<int> TrigMatrixPanel::cellArea (int part, int cell)
{
    return { (int) stepX (cell) - 9, kRowY[part] - 11, 19, 22 };
}

void TrigMatrixPanel::applyDimming()
{
    const bool d = drums(), idle = randomIdle();
    auto dim = [] (juce::Component* c, bool off) { if (c != nullptr) c->setAlpha (off ? dimAlpha : 1.0f); };
    for (auto& k : knobs)
    {
        const auto id = k->getComponentID();
        if (id == TmParams::mapX || id == TmParams::mapY || id == TmParams::randomness) dim (k.get(), ! d);
        if (id.startsWith ("length")) dim (k.get(), d);
    }
    for (auto& p : pills)
    {
        if (p->getComponentID() == TmParams::resolution) dim (p.get(), ! d);
        if (p->getComponentID() == TmParams::cycle)      dim (p.get(), idle);
    }
    dim (seedBox.get(), idle);
    dim (&newSeed, idle);
    dimKey = (d ? 1 : 0) + (idle ? 2 : 0);
}

void TrigMatrixPanel::timerCallback()
{
    if (zoomMenu.getSelectedId() != proc.getZoom() + 1)         // a project was loaded with the window open
    {
        zoomMenu.setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
        if (onZoomChosen) onZoomChosen (proc.getZoom());
    }

    const State before = state;
    state.s = TmParams::read (apvts);
    TrigMatrixDisplay::Snapshot now;
    if (proc.getDisplay().read (now)) state.d = now;

    const auto& a = before.s;
    const auto& b = state.s;
    if (dimKey != (drums() ? 1 : 0) + (randomIdle() ? 2 : 0))
    {
        applyDimming();
        backdrop.repaint();
        repaint();
        for (int i = 0; i < 3; ++i) shownPlaying[i] = playingCell (i);
        return;
    }

    const auto areas = liveAreas();
    const bool point = a.x != b.x || a.y != b.y;
    if (point) { repaint (areas[0]); repaint (areas[1]); }

    bool lanes = point || a.accents != b.accents || a.resolution != b.resolution || before.d.running != state.d.running;
    for (int i = 0; i < 3; ++i)
    {
        lanes = lanes || a.density[i] != b.density[i] || a.length[i] != b.length[i] || before.d.lift[i] != state.d.lift[i];
        if (a.density[i] != b.density[i]) repaint (areas[3 + i]);
        if (a.length[i] != b.length[i])   repaint (areas[6 + i]);
    }
    if (lanes) repaint (areas[2]);
    for (int i = 0; i < 3; ++i)             // the play head moving: only the cell it left and the cell it reached
    {
        const int cell = playingCell (i);
        if (! lanes && (cell != shownPlaying[i] || before.d.step != state.d.step))
        {
            if (shownPlaying[i] >= 0) repaint (cellArea (i, shownPlaying[i]));
            if (cell >= 0)            repaint (cellArea (i, cell));
        }
        shownPlaying[i] = cell;
    }
    if (! (before.d == state.d)) repaint (areas[9]);
    if (a.randomness != b.randomness || a.swing != b.swing) repaint (areas[10]);
    if (a.velocity != b.velocity || a.accentVelocity != b.accentVelocity) repaint (areas[11]);
}

// ------------------------------------------------------------------------------------------------ fixed artwork

void TrigMatrixPanel::paintBackdrop (juce::Graphics& g)
{
    const bool d = drums(), idle = randomIdle();
    const float mapA = d ? 1.0f : dimAlpha, lengthA = d ? dimAlpha : 1.0f, seedA = idle ? dimAlpha : 1.0f;

    g.setColour (panel());
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 12.0f);

    // Header
    textIn (g, "TRIGMATRIX", titleFont(), titleCentre, titleBaseline, goldText(), juce::Justification::centred);
    g.setColour (gold());
    g.fillRect (200.0f, 24.6f, ornamentLeftEnd - 200.0f, 0.8f);
    g.fillRect (ornamentRightStart, 24.6f, 700.0f - ornamentRightStart, 0.8f);
    g.fillEllipse (198.2f, 23.2f, 3.6f, 3.6f);
    g.fillEllipse (698.2f, 23.2f, 3.6f, 3.6f);
    label (g, "PARTICLEDOTS", 22.0f, 30.0f, muted(), 2.5f, juce::Justification::centredLeft);

    // ---- Pattern map
    frame (g, 14.0f, 56.0f, 220.0f, 292.0f, "PATTERN MAP");
    const auto m = mapSquare();
    g.setColour (gold().withAlpha (0.7f * mapA));
    g.drawRoundedRectangle (m.getX() - 10.0f, m.getY() - 6.0f, m.getWidth() + 20.0f, m.getHeight() + 14.0f, 6.0f, 0.6f);
    g.setColour (muted().withMultipliedAlpha (mapA));
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 5; ++j)
            g.fillEllipse (m.getX() + (float) i * m.getWidth() / 4.0f - 2.2f, m.getBottom() + 1.0f - (float) j * m.getHeight() / 4.0f - 2.2f, 4.4f, 4.4f);
    ring (g, 72.0f, 292.0f, 26.0f, mapA);
    ring (g, 176.0f, 292.0f, 26.0f, mapA);

    // ---- Parts and steps
    frame (g, 256.0f, 56.0f, 630.0f, 292.0f, "PARTS" + dot() + "STEPS", true);
    label (g, "DENSITY", (float) kDensityX, 80.0f, goldText(), 1.5f);
    label (g, "LENGTH", (float) kLengthX, 80.0f, goldText().withMultipliedAlpha (lengthA), 1.5f);
    if (d) for (int b = 0; b < 4; ++b) label (g, juce::String (b + 1), stepX (b * 8), 80.0f, muted(), 0.0f);
    else   label (g, "EACH CELL IS A 1/16", stepX (15), 80.0f, muted(), 1.2f);
    for (int k = 0; k < 3; ++k)
    {
        const float cy = (float) kRowY[k];
        label (g, kRowName[k], stepX (0) - 4.0f, cy - 17.0f, goldText(), 1.5f, juce::Justification::centredLeft);
        ring (g, (float) kDensityX, cy, 26.0f, 1.0f);
        ring (g, (float) kLengthX, cy, 26.0f, lengthA);
        g.setColour (gold());
        line (g, { { (float) kDensityX + 31.0f, cy }, { 345.0f, cy } });
        g.setColour (gold().withMultipliedAlpha (lengthA));
        line (g, { { (float) kLengthX - 31.0f, cy }, { stepX (31) + 10.0f, cy } }, d);
    }
    // legend
    drawLamp (g, stepX (0), 329.0f, false, 3.0f);
    label (g, "REST", stepX (0) + 10.0f, 333.0f, muted(), 1.2f, juce::Justification::centredLeft);
    g.setColour (lamp());
    g.fillEllipse (stepX (5) - 2.9f, 326.1f, 5.8f, 5.8f);
    label (g, "HIT", stepX (5) + 10.0f, 333.0f, muted(), 1.2f, juce::Justification::centredLeft);
    g.setColour (lamp().withAlpha (0.22f));
    g.fillEllipse (stepX (9) - 8.0f, 321.0f, 16.0f, 16.0f);
    g.setColour (lamp());
    g.fillEllipse (stepX (9) - 4.6f, 324.4f, 9.2f, 9.2f);
    label (g, "ACCENT", stepX (9) + 12.0f, 333.0f, muted(), 1.2f, juce::Justification::centredLeft);
    g.setColour (text());
    g.drawRoundedRectangle (stepX (16) - 6.5f, 321.0f, 13.0f, 16.0f, 4.0f, 0.9f);
    label (g, "PLAYING NOW", stepX (16) + 12.0f, 333.0f, muted(), 1.2f, juce::Justification::centredLeft);

    // the map feeds the three parts (Drums mode)
    if (d)
    {
        g.setColour (gold());
        line (g, { { 204.0f, 178.0f }, { 245.0f, 178.0f } });
        line (g, { { 267.0f, 128.0f }, { 245.0f, 128.0f }, { 245.0f, 288.0f }, { 267.0f, 288.0f } });
        line (g, { { 245.0f, 208.0f }, { 267.0f, 208.0f } });
        node (g, 204.0f, 178.0f);
        g.setColour (gold());
        g.fillEllipse (243.0f, 176.0f, 4.0f, 4.0f);
        g.fillEllipse (243.0f, 206.0f, 4.0f, 4.0f);
    }

    // ---- Clock
    frame (g, 14.0f, 368.0f, 220.0f, 222.0f, "CLOCK");
    label (g, "RESOLUTION", 124.0f, 484.0f, goldText().withMultipliedAlpha (mapA), 1.5f);
    label (g, "PULSES PER QUARTER NOTE", 124.0f, 534.0f, muted().withMultipliedAlpha (mapA), 0.6f);
    label (g, "4 = 1/16 STEPS ONLY", 124.0f, 556.0f, muted().withMultipliedAlpha (mapA), 0.6f);
    label (g, "8 AND 24 SOUND ALIKE", 124.0f, 572.0f, muted().withMultipliedAlpha (mapA), 0.6f);

    // ---- Variation
    frame (g, 256.0f, 368.0f, 264.0f, 222.0f, "VARIATION");
    ring (g, 322.0f, 424.0f, 31.0f, mapA);
    ring (g, 454.0f, 424.0f, 31.0f, 1.0f);
    label (g, "RANDOMNESS", 322.0f, 466.0f, text().withMultipliedAlpha (mapA), 1.6f);
    label (g, "SWING", 454.0f, 466.0f, text(), 1.6f);
    label (g, "SEED", 276.0f, 505.0f, goldText().withMultipliedAlpha (seedA), 1.5f, juce::Justification::centredLeft);
    label (g, "CYCLE", 276.0f, 544.0f, goldText().withMultipliedAlpha (seedA), 1.5f, juce::Justification::centredLeft);
    label (g, "USED ONLY WITH RANDOMNESS", 388.0f, 574.0f, muted().withMultipliedAlpha (seedA), 0.5f);

    // ---- Output
    frame (g, 536.0f, 368.0f, 350.0f, 222.0f, "OUTPUT");
    for (int k = 0; k < 3; ++k)
        label (g, kRowName[k], 554.0f, 402.0f + 30.0f * (float) k, text(), 1.4f, juce::Justification::centredLeft);
    label (g, "CHANNEL", 554.0f, 492.0f, text(), 1.4f, juce::Justification::centredLeft);
    label (g, "VELOCITY", 817.0f, 386.0f, goldText(), 1.5f);
    ring (g, 782.0f, 424.0f, 26.0f, 1.0f);
    ring (g, 852.0f, 424.0f, 26.0f, 1.0f);
    label (g, "NORMAL", 782.0f, 461.0f, text(), 1.2f);
    label (g, "ACCENT", 852.0f, 461.0f, text(), 1.2f);
    label (g, "ACCENTS", 554.0f, 544.0f, goldText(), 1.5f, juce::Justification::centredLeft);
    label (g, "NOTES ONLY" + dot() + "OTHER MIDI PASSES THROUGH", 711.0f, 574.0f, muted(), 0.5f);

    // Flow lines: the clock and the variation controls act on the parts; the parts feed the output
    g.setColour (gold());
    line (g, { { 234.0f, 418.0f }, { 245.0f, 418.0f }, { 245.0f, 334.0f }, { 256.0f, 334.0f } });
    line (g, { { 388.0f, 368.0f }, { 388.0f, 348.0f } });
    line (g, { { 700.0f, 348.0f }, { 700.0f, 368.0f } });
    for (const auto& p : { juce::Point<float> { 234.0f, 418.0f }, { 256.0f, 334.0f }, { 388.0f, 368.0f }, { 388.0f, 348.0f },
                           { 700.0f, 348.0f }, { 700.0f, 368.0f } })
        node (g, p.x, p.y);
}

// ------------------------------------------------------------------------------------------------ live drawing

void TrigMatrixPanel::paintOverChildren (juce::Graphics& g)
{
    // Only what lies in the area being redrawn is drawn (text is the expensive part).
    const auto areas = liveAreas();
    const bool d = drums();
    const float mapA = d ? 1.0f : dimAlpha, lengthA = d ? dimAlpha : 1.0f;
    const auto& s = state.s;

    if (g.clipRegionIntersects (areas[0]))
    {
        const auto m = mapSquare();
        const float px = m.getX() + (float) s.x / 255.0f * m.getWidth();
        const float py = m.getBottom() + 1.0f - (float) s.y / 255.0f * m.getHeight();
        g.setColour (gold().withAlpha (0.6f * mapA));
        g.fillRect (m.getX(), py - 0.25f, m.getWidth(), 0.5f);
        g.fillRect (px - 0.25f, m.getY(), 0.5f, m.getHeight() + 2.0f);
        g.setColour (lamp().withAlpha (0.22f * mapA));
        g.fillEllipse (px - 11.0f, py - 11.0f, 22.0f, 22.0f);
        g.setColour (lamp().withMultipliedAlpha (mapA));
        g.fillEllipse (px - 5.0f, py - 5.0f, 10.0f, 10.0f);
    }
    if (g.clipRegionIntersects (areas[1]))
    {
        label (g, "X  " + valueText (TmParams::mapX), 72.0f, 336.0f, text().withMultipliedAlpha (mapA), 1.4f);
        label (g, "Y  " + valueText (TmParams::mapY), 176.0f, 336.0f, text().withMultipliedAlpha (mapA), 1.4f);
    }

    if (g.clipRegionIntersects (areas[2]))
        for (int k = 0; k < 3; ++k)
        {
            const float cy = (float) kRowY[k];
            const int playing = playingCell (k);
            if (playing >= 0 && g.clipRegionIntersects (cellArea (k, playing)))
            {
                g.setColour (text().withAlpha (0.85f));
                g.drawRoundedRectangle (stepX (playing) - 6.5f, cy - 9.0f, 13.0f, 18.0f, 4.0f, 0.9f);
            }
            for (int i = 0; i < trig::kSteps; ++i)
            {
                if (! g.clipRegionIntersects (cellArea (k, i))) continue;
                const auto c = cellAt (k, i);
                const float x = stepX (i);
                if (c == Cell::rest)
                {
                    g.setColour (muted().withAlpha (0.75f));
                    g.drawEllipse (x - 2.2f, cy - 2.2f, 4.4f, 4.4f, 0.8f);
                }
                else if (c == Cell::hit)
                {
                    g.setColour (lamp());
                    g.fillEllipse (x - 2.9f, cy - 2.9f, 5.8f, 5.8f);
                }
                else if (c == Cell::accent)
                {
                    g.setColour (lamp().withAlpha (0.22f));
                    g.fillEllipse (x - 8.0f, cy - 8.0f, 16.0f, 16.0f);
                    g.setColour (lamp());
                    g.fillEllipse (x - 4.6f, cy - 4.6f, 9.2f, 9.2f);
                }
            }
            if (! d && g.clipRegionIntersects ({ 660, kRowY[k] - 28, 150, 15 }))
                label (g, juce::String (hitsInLane (k)) + " OF " + juce::String (s.length[k]) + " HITS", stepX (31) + 4.0f, cy - 17.0f,
                       muted(), 0.8f, juce::Justification::centredRight);
        }

    for (int k = 0; k < 3; ++k)
    {
        const float y = (float) kRowY[k] + 38.0f;
        if (g.clipRegionIntersects (areas[3 + k])) label (g, valueText (TmParams::densityIds[k]), (float) kDensityX, y, muted(), 0.8f);
        if (g.clipRegionIntersects (areas[6 + k])) label (g, valueText (TmParams::lengthIds[k]), (float) kLengthX, y, muted().withMultipliedAlpha (lengthA), 0.8f);
    }

    if (g.clipRegionIntersects (areas[9]))
    {
        const bool on = state.d.running != 0;
        drawLamp (g, 42.0f, 398.0f, on);
        label (g, on ? "LOGIC PLAYING" : "LOGIC STOPPED", 54.0f, 402.0f, on ? text() : muted(), 1.4f, juce::Justification::centredLeft);
        label (g, clockText(), 124.0f, 428.0f, text(), 1.0f, juce::Justification::centred, 13.0f, true);
        label (g, juce::String ((double) state.d.bpm10 / 10.0, 1) + " BPM FROM LOGIC", 124.0f, 448.0f, muted(), 1.0f);
    }
    if (g.clipRegionIntersects (areas[10]))
    {
        label (g, valueText (TmParams::randomness), 322.0f, 480.0f, muted().withMultipliedAlpha (mapA), 0.8f);
        label (g, valueText (TmParams::swing), 454.0f, 480.0f, muted(), 0.8f);
    }
    if (g.clipRegionIntersects (areas[11]))
    {
        label (g, valueText (TmParams::velocity), 782.0f, 475.0f, muted(), 0.8f);
        label (g, valueText (TmParams::accentVelocity), 852.0f, 475.0f, muted(), 0.8f);
    }
}

// ================================================================================================ editor

TrigMatrixAudioProcessorEditor::TrigMatrixAudioProcessorEditor (TrigMatrixAudioProcessor& p)
    : AudioProcessorEditor (p), proc (p), panel (p)
{
    addAndMakeVisible (panel);
    panel.onZoomChosen = [this] (int z) { applyZoom (z); };
    setResizable (false, false);
    applyZoom (proc.getZoom());
}

void TrigMatrixAudioProcessorEditor::applyZoom (int z)
{
    proc.setZoom (z);
    const float s = TrigMatrixAudioProcessor::kZooms[proc.getZoom()];
    setSize (juce::roundToInt ((float) TrigMatrixPanel::W * s), juce::roundToInt ((float) TrigMatrixPanel::H * s));
    resized();
}

void TrigMatrixAudioProcessorEditor::paint (juce::Graphics& g) { g.fillAll (TmStyle::window()); }

void TrigMatrixAudioProcessorEditor::resized()
{
    const float s = TrigMatrixAudioProcessor::kZooms[proc.getZoom()];
    panel.setTransform (juce::AffineTransform::scale (s));
    panel.setBounds (0, 0, TrigMatrixPanel::W, TrigMatrixPanel::H);
}
