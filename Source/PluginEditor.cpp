#include "PluginEditor.h"
#include "Colours.h"

using namespace RepColours;

namespace
{
    constexpr int W = 1200;
    constexpr int H = 676;
    constexpr int margin = 14;
    constexpr int headerH = 50;
    constexpr int globalH = 196;
    constexpr int rowH = 90;
    constexpr int rowGap = 8;

    const juce::Colour pitchCol = accent;       // Orange
    const juce::Colour scaleCol = env;          // Gelb
    const juce::Colour loopCol  = delayCol;     // Tuerkis
    const juce::Colour midiCol  = reverbCol;    // Lavendel
    const juce::Colour varyCol  = clip;         // Rot

    void drawCard (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title, juce::Colour c)
    {
        auto f = r.toFloat();
        g.setColour (card);
        g.fillRoundedRectangle (f, 10.0f);
        g.setColour (cardBorder);
        g.drawRoundedRectangle (f.reduced (0.5f), 10.0f, 1.0f);
        if (title.isNotEmpty())
        {
            g.setColour (c);
            g.fillRoundedRectangle ((float) r.getX() + 12.0f, (float) r.getY() + 13.0f, 3.0f, 11.0f, 1.5f);
            g.setColour (text);
            g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
            g.drawText (title, r.getX() + 21, r.getY() + 8, 200, 20, juce::Justification::centredLeft);
        }
    }

    void smallLabel (juce::Graphics& g, const juce::String& t, juce::Rectangle<int> r, juce::Justification j = juce::Justification::centredLeft)
    {
        g.setColour (textDim);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText (t, r, j);
    }

    // Farbe des Length-Reglers wie die LED am Modul: rot = durch 2 teilbar, blau = durch 3, violett = beides
    juce::Colour lengthColour (int steps)
    {
        if (steps == 0)      return accent2;
        if (steps % 6 == 0)  return slotD;
        if (steps % 2 == 0)  return clip;
        if (steps % 3 == 0)  return slotB;
        return text;
    }
}

//==============================================================================
ChannelRow::ChannelRow (RepetitorProcessor& p, int channel)
    : proc (p), ch (channel), steps (p, channel)
{
    const auto col = slot (ch);
    auto& a = proc.apvts;

    onButton.getProperties().set ("accent", col.toString());
    onButton.setTooltip ("Channel on / off. Off: the loop keeps running, but no notes are sent.");
    addAndMakeVisible (onButton);
    onAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (a, ParamIDs::chOn (ch), onButton);

    srcBox.addItemList (sourceNames, 1);
    srcBox.setTooltip ("Speed of this channel: a note value synced to the DAW tempo, or MIDI IN (every incoming note is a trigger).");
    lenBox.addItemList (channelLengthNames(), 1);
    lenBox.setTooltip ("Loop length for this channel. GLOBAL follows the big Length knob. INF = always new notes. "
                       "Tip: drag over the steps to pick your own loop, drag the box to move it, double-click to go back to GLOBAL.");
    juce::StringArray outs;
    for (int i = 1; i <= 16; ++i) outs.add ("CH " + juce::String (i));
    outBox.addItemList (outs, 1);
    outBox.setTooltip ("MIDI channel this voice is sent on");
    for (auto* b : { &srcBox, &lenBox, &outBox })
    {
        b->getProperties().set ("accent", col.toString());
        addAndMakeVisible (b);
    }
    srcAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (a, ParamIDs::chSrc (ch), srcBox);
    lenAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (a, ParamIDs::chLen (ch), lenBox);
    outAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (a, ParamIDs::chOut (ch), outBox);

    kGate.setup (*this, a, ParamIDs::chGate (ch), "Gate", col, true);
    kGate.slider.setTooltip ("Note length in % of the step. Fully right = legato.");
    kOct.setup (*this, a, ParamIDs::chOct (ch), "Oct", col, true);
    kOct.slider.getProperties().set ("bipolar", true);
    kOct.slider.setTooltip ("Octave offset for this channel");

    addAndMakeVisible (steps);
}

void ChannelRow::paint (juce::Graphics& g)
{
    const auto col = slot (ch);
    auto r = getLocalBounds();
    drawCard (g, r, {}, col);

    // Farbstreifen + Nummer
    g.setColour (col);
    g.fillRoundedRectangle ((float) r.getX(), (float) r.getY() + 10.0f, 4.0f, (float) r.getHeight() - 20.0f, 2.0f);
    g.setColour (col.withAlpha (0.16f));
    g.fillRoundedRectangle (badgeArea.toFloat(), 8.0f);
    g.setColour (col);
    g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    g.drawText (juce::String (ch + 1), badgeArea, juce::Justification::centred);

    smallLabel (g, "RATE", srcBox.getBounds().withY (12).withHeight (14));
    smallLabel (g, "LENGTH", lenBox.getBounds().withY (12).withHeight (14));
    smallLabel (g, "MIDI OUT", outBox.getBounds().withY (12).withHeight (14));

    // Note
    auto na = noteArea.toFloat();
    g.setColour (inset);
    g.fillRoundedRectangle (na, 8.0f);
    if (glow > 0.01f)
    {
        g.setColour (col.withAlpha (0.35f * glow));
        g.fillRoundedRectangle (na, 8.0f);
    }
    g.setColour (col.withAlpha (0.4f + 0.6f * glow));
    g.drawRoundedRectangle (na.reduced (0.5f), 8.0f, 1.2f);

    const int note = proc.view[(size_t) ch].lastNote.load();
    g.setColour (text);
    g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    g.drawText (noteName (note), noteArea.withTrimmedBottom (16), juce::Justification::centred);
    const int len = proc.effectiveLength (ch);
    smallLabel (g, len == 0 ? juce::String ("INF") : "LOOP " + juce::String (len), noteArea.withTrimmedTop (noteArea.getHeight() - 26).withTrimmedBottom (8),
                juce::Justification::centred);
}

void ChannelRow::resized()
{
    auto r = getLocalBounds().reduced (14, 10);
    auto left = r.removeFromLeft (54);
    badgeArea = left.removeFromTop (36).withSizeKeepingCentre (40, 34);
    onButton.setBounds (left.withSizeKeepingCentre (54, 22).translated (0, 4));
    r.removeFromLeft (10);

    auto combo = [&] (juce::ComboBox& b, int w)
    {
        auto c = r.removeFromLeft (w);
        b.setBounds (c.getX(), 30, c.getWidth(), 26);
        r.removeFromLeft (8);
    };
    combo (srcBox, 98);
    combo (lenBox, 86);
    kGate.setBounds (r.removeFromLeft (56).withTrimmedTop (-2), 14);
    r.removeFromLeft (4);
    kOct.setBounds (r.removeFromLeft (56).withTrimmedTop (-2), 14);
    r.removeFromLeft (8);
    combo (outBox, 82);

    noteArea = r.removeFromRight (78);
    r.removeFromRight (12);
    steps.setBounds (r);
}

void ChannelRow::refresh()
{
    auto& v = proc.view[(size_t) ch];
    const int f = v.flash.load();
    if (f != shownFlash)
    {
        shownFlash = f;
        if (v.note.load() >= 0) glow = 1.0f;
    }
    else
        glow *= 0.82f;
    steps.repaint();
    repaint (noteArea.expanded (2));
}

//==============================================================================
RepetitorEditor::RepetitorEditor (RepetitorProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setLookAndFeel (&lnf);
    auto& a = processor.apvts;

    newButton.getProperties().set ("primary", true);
    newButton.setTooltip ("Roll new random values for all four loops");
    newButton.onClick = [this] { processor.requestNew(); };
    resetButton.setTooltip ("INIT: set every control back to its default (scale, spread, length, vary, channels ...). Your notes stay, press NEW for new ones.");
    resetButton.onClick = [this] { processor.initAll(); };
    addAndMakeVisible (newButton);
    addAndMakeVisible (resetButton);
    menuButton.setTooltip ("Settings: keyboard range");
    menuButton.onClick = [this] { showMenu(); };
    addAndMakeVisible (menuButton);

    // Pitch
    kRoot.setup   (*this, a, ParamIDs::root,   "Root",    pitchCol);
    kOctave.setup (*this, a, ParamIDs::octave, "Octave",  pitchCol);
    kSpread.setup (*this, a, ParamIDs::spread, "Spread",  pitchCol);
    kDownUp.setup (*this, a, ParamIDs::downUp, "Down/Up", pitchCol);
    kDownUp.slider.getProperties().set ("bipolar", true);
    kRoot.slider.setTooltip ("Root note of the scale");
    kOctave.slider.setTooltip ("Octave of the root note (C3 = MIDI note 60)");
    kSpread.slider.setTooltip ("How far notes can move away from the root: 0 to 24 semitones");
    kDownUp.slider.setTooltip ("Up: from the root upwards. Down: from the root downwards. Centre: around the root.");

    // Scale
    famSwitch   = std::make_unique<ChoiceSwitch> (*a.getParameter (ParamIDs::family), juce::StringArray { "MAJOR", "MINOR" }, scaleCol);
    flavSwitch  = std::make_unique<ChoiceSwitch> (*a.getParameter (ParamIDs::flavor), juce::StringArray { "-", "-", "-" }, scaleCol);
    countSwitch = std::make_unique<ChoiceSwitch> (*a.getParameter (ParamIDs::count),  juce::StringArray { "FEW", "MORE", "ALL" }, scaleCol);
    for (auto* s : { famSwitch.get(), flavSwitch.get(), countSwitch.get() })
        addAndMakeVisible (s);
    for (auto* s : { famSwitch.get(), flavSwitch.get(), countSwitch.get() })
        s->onClick = [this] { processor.usePresetScale(); };
    famSwitch->setTooltip ("Major or minor");
    flavSwitch->setTooltip ("Major: Penta, Blues, Bright (lydian). Minor: Penta, Dorian, Dark (phrygian).");
    countSwitch->setTooltip ("Number of notes: few (chord tones), more (pentatonic), all");

    // Loop
    kLength.setup  (*this, a, ParamIDs::length,  "Length",  loopCol);
    kDensity.setup (*this, a, ParamIDs::density, "Density", loopCol);
    kLength.slider.setTooltip ("INF (fully right): always new random notes. Turn it down to loop the most recent notes "
                               "(1 to 32 steps). Colour: red = divisible by 2, blue = by 3, violet = both.");
    kDensity.slider.setTooltip ("Rhythm mode only: how many steps play a note");
    kLength.slider.onValueChange = [this] { updateLengthColour(); };
    updateLengthColour();

    rhythmButton.getProperties().set ("style", "labelled");
    rhythmButton.getProperties().set ("accent", loopCol.toString());
    rhythmButton.setTooltip ("Off: every trigger plays a note (pass-through). On: random repeating rhythm, set by Density.");
    addAndMakeVisible (rhythmButton);
    rhythmAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (a, ParamIDs::rhythm, rhythmButton);


    // Vary
    kSkip.setup      (*this, a, ParamIDs::skip,      "Skip",   varyCol, true);
    kOctChance.setup (*this, a, ParamIDs::octChance, "Octave", varyCol, true);
    kSkip.slider.setTooltip ("Chance that a note is left out. Rolled fresh on every trigger, also when looping.");
    kOctChance.slider.setTooltip ("Chance that a note jumps one octave (direction below). Rolled fresh on every trigger.");
    octDirSwitch = std::make_unique<ChoiceSwitch> (*a.getParameter (ParamIDs::octDir), juce::StringArray { "DOWN", "BOTH", "UP" }, varyCol);
    octDirSwitch->setTooltip ("Direction of the octave jumps");
    addAndMakeVisible (*octDirSwitch);

    // MIDI
    inBox.addItemList ({ "ANY NOTE", "C1-D#1" }, 1);
    inBox.getProperties().set ("accent", midiCol.toString());
    addAndMakeVisible (inBox);
    inAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (a, ParamIDs::inMode, inBox);

    thruButton.getProperties().set ("style", "labelled");
    thruButton.getProperties().set ("accent", midiCol.toString());
    addAndMakeVisible (thruButton);
    thruButton.setTooltip ("Also pass the incoming notes through");
    thruAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (a, ParamIDs::thru, thruButton);

    kVel.setup (*this, a, ParamIDs::velocity, "Velocity", midiCol, true);
    kVel.slider.setTooltip ("Velocity of the notes (MIDI IN channels use the velocity of the incoming note)");
    kHuman.setup (*this, a, ParamIDs::humanize, "Humanize", midiCol, true);
    kHuman.slider.setTooltip ("Random velocity variation per note, so it sounds less mechanical");

    for (int c = 0; c < numChannels; ++c)
    {
        rows[(size_t) c] = std::make_unique<ChannelRow> (processor, c);
        addAndMakeVisible (*rows[(size_t) c]);
    }

    timerCallback();
    setResizable (true, true);
    setResizeLimits (W * 6 / 10, H * 6 / 10, W * 2, H * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) W / (double) H);
    setSize (W, H);   // oeffnet immer in 100 % (wie One Shooter, Quad Shooter, Drift Station)
    startTimerHz (30);
}

RepetitorEditor::~RepetitorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void RepetitorEditor::updateLengthColour()
{
    const int idx = juce::jlimit (0, 11, (int) processor.apvts.getRawParameterValue (ParamIDs::length)->load());
    kLength.slider.getProperties().set ("accent", lengthColour (lengthSteps[(size_t) idx]).toString());
    kLength.slider.repaint();
}

void RepetitorEditor::paint (juce::Graphics& g)
{
    g.addTransform (juce::AffineTransform::scale (scale));
    g.setGradientFill (juce::ColourGradient (bgTop, 0.0f, 0.0f, bgBottom, 0.0f, (float) H, false));
    g.fillAll();

    // Header wie bei One Shooter, Quad Shooter und Drift Station: Logo, Titel 19 pt, "by Dani Koenig · Version"
    {
        const auto header = juce::Rectangle<int> (margin, 6, 400, 40);
        const float x0 = (float) header.getX() + 1.0f, base = (float) header.getY() + 30.0f;
        const float hs[] { 0.55f, 1.0f, 0.4f, 0.75f };
        for (int c = 0; c < numChannels; ++c)
        {
            g.setColour (slot (c));
            const float h = 20.0f * hs[c];
            g.fillRoundedRectangle (x0 + (float) c * 6.5f, base - h, 4.5f, h, 1.5f);
        }
        g.setColour (text);
        g.setFont (juce::FontOptions (19.0f, juce::Font::bold));
        g.drawText (REPETITOR_INSTRUMENT ? "REPETITOR INSTRUMENT" : "REPETITOR", header.getX() + 34, header.getY() + 4, 300, 22, juce::Justification::centredLeft);
        g.setColour (textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (juce::String::fromUTF8 ("by Dani Koenig  \xc2\xb7  v") + JucePlugin_VersionString,
                    header.getX() + 34, header.getY() + 24, 220, 14, juce::Justification::centredLeft);
    }

    drawCard (g, secPitch, "PITCH", pitchCol);
    drawCard (g, secScale, "SCALE", scaleCol);
    drawCard (g, secLoop,  "LOOP",  loopCol);
    drawCard (g, secVary,  "VARY",  varyCol);
    drawCard (g, secMidi,  "MIDI",  midiCol);
    smallLabel (g, "OCT", octDirLabel);

    // Skalen-Schalter beschriften
    smallLabel (g, "MODE",   famSwitch->getBounds().withX (secScale.getX() + 14).withWidth (60));
    smallLabel (g, "FLAVOR", flavSwitch->getBounds().withX (secScale.getX() + 14).withWidth (60));
    smallLabel (g, "COUNT",  countSwitch->getBounds().withX (secScale.getX() + 14).withWidth (60));
    smallLabel (g, "INPUT",  inLabel);

    // Skalenname + Mini-Keyboard mit den Skalentoenen
    const int mask = processor.currentMask();
    const bool custom = processor.isCustom();
    const int root = (int) processor.apvts.getRawParameterValue (ParamIDs::root)->load();
    auto info = scaleInfo;
    g.setColour (text);
    g.setFont (juce::FontOptions (13.5f, juce::Font::bold));
    auto nameRow = info.removeFromTop (18);
    g.drawText (noteNames[root] + " " + processor.scaleName(), nameRow, juce::Justification::centredLeft);
    smallLabel (g, custom ? "CLICK KEYS / SWITCH = PRESETS" : "CLICK KEYS TO EDIT", nameRow, juce::Justification::centredRight);
    info.removeFromTop (5);

    bool inScale[12] {};
    for (int d = 0; d < 12; ++d) if (mask & (1 << d)) inScale[(root + d) % 12] = true;
    for (int i : { 0, 2, 4, 5, 7, 9, 11, 1, 3, 6, 8, 10 })   // erst weisse, dann schwarze Tasten
    {
        const auto k = keyRect (i);
        const bool blk = isBlackKey (i);
        const bool isRoot = i == root;
        juce::Colour fill;
        if (blk) fill = inScale[i] ? (isRoot ? accent.darker (0.15f) : scaleCol.darker (0.35f)) : juce::Colour (0xff121316);
        else     fill = inScale[i] ? (isRoot ? accent : scaleCol) : juce::Colour (0xffdfe1e6);
        g.setColour (fill);
        g.fillRoundedRectangle (k, blk ? 2.5f : 3.0f);
        g.setColour (blk ? juce::Colour (0xff3a3c44) : juce::Colour (0xff8d9099));
        g.drawRoundedRectangle (k.reduced (0.5f), blk ? 2.5f : 3.0f, 1.0f);
        if (i == hoverKey && ! isRoot)
        {
            g.setColour (blk ? text : bgBottom);
            g.drawRoundedRectangle (k.reduced (1.5f), 2.5f, 1.6f);
        }
        if (! blk)
        {
            g.setColour (inScale[i] ? bgBottom : juce::Colour (0xff6b6f78));
            g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
            g.drawText (noteNames[i], k.toNearestInt().withTrimmedBottom (1), juce::Justification::centredBottom);
        }
    }
}

bool RepetitorEditor::isBlackKey (int i) { return i == 1 || i == 3 || i == 6 || i == 8 || i == 10; }

juce::Rectangle<float> RepetitorEditor::keyRect (int i) const
{
    // Kleines Klavier: 7 weisse Tasten ueber die ganze Breite, schwarze Tasten oben drauf
    const auto keys = scaleInfo.withTrimmedTop (23).toFloat();
    const float ww = keys.getWidth() / 7.0f;
    static const int whiteIdx[12] { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
    if (! isBlackKey (i))
        return { keys.getX() + ww * (float) whiteIdx[i] + 1.0f, keys.getY(), ww - 2.0f, keys.getHeight() };
    const float bw = ww * 0.58f;
    const float x = keys.getX() + ww * (float) (whiteIdx[i] + 1) - bw * 0.5f;
    return { x, keys.getY(), bw, keys.getHeight() * 0.6f };
}

int RepetitorEditor::keyAt (juce::Point<int> pos) const
{
    const auto pt = pos.toFloat();
    for (int i : { 1, 3, 6, 8, 10 })
        if (keyRect (i).contains (pt)) return i;
    for (int i : { 0, 2, 4, 5, 7, 9, 11 })
        if (keyRect (i).contains (pt)) return i;
    return -1;
}

void RepetitorEditor::mouseDown (const juce::MouseEvent& e)
{
    const int k = keyAt ((e.position / scale).toInt());
    if (k >= 0)
    {
        processor.toggleKey (k);
        repaintArea (scaleInfo.expanded (4));
    }
}

void RepetitorEditor::mouseMove (const juce::MouseEvent& e)
{
    const int k = keyAt ((e.position / scale).toInt());
    if (k != hoverKey)
    {
        hoverKey = k;
        setMouseCursor (k >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaintArea (scaleInfo.expanded (4));
    }
}

void RepetitorEditor::mouseExit (const juce::MouseEvent&)
{
    if (hoverKey >= 0) { hoverKey = -1; repaintArea (scaleInfo.expanded (4)); }
}

void RepetitorEditor::resized()
{
    frameOverlay.attach (*this, 1200.0f);
    // Alles wird im Grundraster 1200 x 676 angeordnet und dann proportional skaliert
    scale = juce::jmax (0.3f, (float) getWidth() / (float) W);
    processor.uiScale.store (scale);
    auto r = juce::Rectangle<int> (0, 0, W, H).reduced (margin, 0);
    auto header = r.removeFromTop (headerH);
    menuButton.setBounds (header.removeFromRight (34).withSizeKeepingCentre (34, 30));
    header.removeFromRight (8);
    newButton.setBounds (header.removeFromRight (84).withSizeKeepingCentre (84, 30));
    header.removeFromRight (8);
    resetButton.setBounds (header.removeFromRight (84).withSizeKeepingCentre (84, 30));

    auto global = r.removeFromTop (globalH);
    secPitch = global.removeFromLeft (282);  global.removeFromLeft (10);
    secScale = global.removeFromLeft (290);  global.removeFromLeft (10);
    secLoop  = global.removeFromLeft (182);  global.removeFromLeft (10);
    secVary  = global.removeFromLeft (190);  global.removeFromLeft (10);
    secMidi  = global;

    // Pitch: 4 Knobs
    {
        auto a = secPitch.reduced (12, 0).withTrimmedTop (40).withTrimmedBottom (26);
        Knob::layoutRow (a, { &kRoot, &kOctave, &kSpread, &kDownUp });
    }
    // Scale: 3 Schalter + Anzeige
    {
        auto a = secScale.reduced (14, 0).withTrimmedTop (32);
        for (auto* s : { famSwitch.get(), flavSwitch.get(), countSwitch.get() })
        {
            s->setBounds (a.removeFromTop (22).withTrimmedLeft (62));
            a.removeFromTop (4);
        }
        a.removeFromTop (2);
        scaleInfo = a.removeFromTop (70);
    }
    // Loop
    {
        auto a = secLoop.reduced (12, 0).withTrimmedTop (36);
        Knob::layoutRow (a.removeFromTop (98), { &kLength, &kDensity });
        a.removeFromTop (14);
        rhythmButton.setBounds (a.removeFromTop (26));
    }
    // Vary
    {
        auto a = secVary.reduced (12, 0).withTrimmedTop (36);
        Knob::layoutRow (a.removeFromTop (88), { &kSkip, &kOctChance }, 14);
        a.removeFromTop (34);
        auto row = a.removeFromTop (26);
        octDirLabel = row.removeFromLeft (30);
        octDirSwitch->setBounds (row);
    }
    // MIDI
    {
        auto a = secMidi.reduced (12, 0).withTrimmedTop (36);
        auto row = a.removeFromTop (26);
        inLabel = row.removeFromLeft (38);
        inBox.setBounds (row);
        a.removeFromTop (8);
        thruButton.setBounds (a.removeFromTop (24));
        a.removeFromTop (4);
        Knob::layoutRow (a.removeFromTop (86), { &kVel, &kHuman }, 14);
    }

    r.removeFromTop (rowGap + 2);
    for (auto& row : rows)
    {
        row->setBounds (r.removeFromTop (rowH));
        r.removeFromTop (rowGap);
    }

    for (auto* c : getChildren())
        if (c != &tooltips)
            c->setTransform (juce::AffineTransform::scale (scale));
}

void RepetitorEditor::MenuButton::paintButton (juce::Graphics& g, bool over, bool)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (over ? cardBorder : card);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (over ? accent : cardBorder.brighter (0.3f));
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
    g.setColour (RepColours::text);
    for (int i = -1; i <= 1; ++i) g.fillRect (r.getCentreX() - 7.0f, r.getCentreY() - 1.0f + (float) i * 5.0f, 14.0f, 2.0f);
}

void RepetitorEditor::showMenu()
{
    juce::PopupMenu m;
    m.setLookAndFeel (&lnf);
    processor.keyRange.addTo (m, "Channel 1", &lnf);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (menuButton).withMinimumWidth (200),
                     [safe = juce::Component::SafePointer<RepetitorEditor> (this)] (int r)
    {
        if (safe == nullptr || r <= 0) return;
        safe->processor.keyRange.handle (r, "Channel 1");
        // der Bereich gilt nur bei einer Note pro Kanal, also gleich einschalten
        if (auto* q = safe->processor.apvts.getParameter (ParamIDs::inMode)) if (r != 9006 && q->getValue() < 0.5f) q->setValueNotifyingHost (1.0f);
    });
}

void RepetitorEditor::timerCallback()
{
    if (const int kb = processor.keyRange.note(), le = processor.keyRange.isLearning(); kb != lastKeyBase || (le != 0) != lastLearn)
    {
        lastKeyBase = kb; lastLearn = le != 0;
        auto n = [kb] (int i) { return KeyRange::name (kb + i); };
        inBox.changeItemText (2, lastLearn ? juce::String ("PRESS A KEY") : n (0) + "-" + n (3));
        if (inBox.getSelectedId() == 2) inBox.setText (inBox.getItemText (1), juce::dontSendNotification);
        inBox.setTooltip ("ANY NOTE: every note triggers all MIDI IN channels. " + n (0) + "-" + n (3) + ": " + n (0) + " triggers channel 1, " + n (1)
                          + " channel 2, " + n (2) + " channel 3, " + n (3) + " channel 4. Move the range in the menu, top right.");
    }
    auto& a = processor.apvts;
    const int fam = (int) a.getRawParameterValue (ParamIDs::family)->load();
    for (auto* s : { famSwitch.get(), flavSwitch.get(), countSwitch.get() })
        s->setDimmed (processor.isCustom());
    flavSwitch->setLabels ({ Scales::flavorName (fam, 0), Scales::flavorName (fam, 1), Scales::flavorName (fam, 2) });

    const int sIdx = processor.isCustom() ? 1000 + processor.currentMask()
                                          : Scales::index (fam, (int) a.getRawParameterValue (ParamIDs::flavor)->load(),
                                                           (int) a.getRawParameterValue (ParamIDs::count)->load());
    const int root = (int) a.getRawParameterValue (ParamIDs::root)->load();
    if (sIdx != shownScale || root != shownRoot)
    {
        shownScale = sIdx;
        shownRoot = root;
        repaintArea (scaleInfo.expanded (4));
    }
    const int len = (int) a.getRawParameterValue (ParamIDs::length)->load();
    if (len != shownLen)
    {
        shownLen = len;
        updateLengthColour();
    }
    for (auto& row : rows)
        row->refresh();
}
