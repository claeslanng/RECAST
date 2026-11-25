#include "PluginEditor.h"

namespace spectra
{
using namespace juce;
using namespace ui;

static const String dot = String::fromUTF8 ("  \xc2\xb7  ");

// =================================================================== content
EditorContent::EditorContent (SpectraProcessor& p)
    : proc (p), slotA (p, 0), slotB (p, 1), map (p), balance (p),
      keyboard (p.keyboardState, MidiKeyboardComponent::horizontalKeyboard)
{
    for (auto* c : std::initializer_list<Component*> { &slotA, &slotB, &map, &balance, &freezeBtn, &loopBtn,
                                                       &formantKeepBtn, &noisePitchBtn, &keyboard })
        addAndMakeVisible (c);

    addAndMakeVisible (presetBtn);
    presetBtn.setTooltip ("Presets: factory settings, your saved presets (they include both samples), save, open folder.");
    presetBtn.onClick = [this] { showPresetMenu(); };

    for (auto* b : { &freezeBtn, &loopBtn })
    {
        b->setClickingTogglesState (true);
        b->getProperties().set ("caps", true);
    }
    freezeBtn.setTooltip ("Freeze: hold the sound at the start position (marker on the map).");
    loopBtn.setTooltip ("Loop between Loop Start and Loop End, crossfaded partial by partial. Right-click the map to set the points.");
    formantKeepBtn.setTooltip ("Keep the formants (the body of the sound) in place when you play higher or lower notes.");
    noisePitchBtn.setTooltip ("Transpose the noise layer with the played note (always on for unpitched sounds).");
    freezeAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::freeze, freezeBtn);
    loopAtt   = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::loop, loopBtn);
    keepAtt   = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::formantKeep, formantKeepBtn);
    noiseAtt  = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::noisePitch, noisePitchBtn);

    knob (param::morph, "Morph", reshape)->setTooltip ("Blend from sample A to sample B, harmonic by harmonic.");
    knob (param::speed, "Stretch", reshape)->setTooltip ("Playback speed through the sample; pitch is unchanged.");
    knob (param::formant, "Formant", reshape)->setTooltip ("Shift the spectral envelope up or down (+-12 semitones).");
    knob (param::inharm, "Inharm.", reshape)->setTooltip ("Stretch (+) or squeeze (-) the upper partials, like a piano or bell.");
    knob (param::partials, "Partials", reshape)->setTooltip ("How many partials play (the strongest first).");
    knob (param::blur, "Blur", reshape)->setTooltip ("Smooth the partial levels over time.");

    knob (param::posStart, "Position", playback)->setTooltip ("Where in the sample notes start. Click or drag on the map too.");
    knob (param::loopStart, "Loop Start", playback);
    knob (param::loopEnd, "Loop End", playback);
    knob (param::loopFade, "X-Fade", playback)->setTooltip ("Loop crossfade length, as a share of the loop.");

    knob (param::balance, "Harm/Noise", tone)->setTooltip ("Left: sines only. Centre: both. Right: noise only.");
    knob (param::transient, "Transient", tone)->setTooltip ("Level of the original attack (first 30 ms).");

    knob (param::attack, "Attack", amp);
    knob (param::decay, "Decay", amp);
    knob (param::sustain, "Sustain", amp);
    knob (param::release, "Release", amp);
    knob (param::velSens, "Velocity", amp)->setTooltip ("How much key velocity changes the level.");

    knob (param::root, "Root", global)->setTooltip ("Root note override. Auto = use the detected pitch.");
    knob (param::glide, "Glide", global);
    knob (param::bendRange, "Bend", global)->setTooltip ("Pitch-bend range in semitones.");
    knob (param::quality, "Quality", global)->setTooltip ("Maximum partials per voice: lower it to save CPU.");
    knob (param::gain, "Output", global);

    keyboard.setAvailableRange (21, 108);
    keyboard.setOctaveForMiddleC (5);   // FL Studio naming
    keyboard.setColour (MidiKeyboardComponent::whiteNoteColourId, Colour (0xffe9ecef));
    keyboard.setColour (MidiKeyboardComponent::blackNoteColourId, Colour (0xff15181c));
    keyboard.setColour (MidiKeyboardComponent::keySeparatorLineColourId, Colour (0xffc4c9cf));
    keyboard.setColour (MidiKeyboardComponent::keyDownOverlayColourId, colours::teal);
    keyboard.setColour (MidiKeyboardComponent::mouseOverKeyOverlayColourId, colours::teal.withAlpha (0.3f));
    keyboard.setColour (MidiKeyboardComponent::shadowColourId, Colours::transparentBlack);
    keyboard.setColour (MidiKeyboardComponent::upDownButtonBackgroundColourId, colours::panel);
    keyboard.setColour (MidiKeyboardComponent::upDownButtonArrowColourId, colours::text);
    keyboard.setScrollButtonsVisible (false);
    keyboard.setWantsKeyboardFocus (false);

    setSize (designW, designH);
}

EditorContent::~EditorContent() = default;

Knob* EditorContent::knob (const char* id, const String& title, OwnedArray<Knob>& into)
{
    auto* k = into.add (new Knob (proc.state, id, title));
    addAndMakeVisible (k);
    return k;
}

void EditorContent::resized()
{
    const int m = 16;
    header = { 0, 0, designW, 76 };
    auto top = header.reduced (m + 8, 14);
    infoBox = top.removeFromRight (256);
    top.removeFromRight (10);
    slotB.setBounds (top.removeFromRight (164));
    top.removeFromRight (10);
    slotA.setBounds (top.removeFromRight (184));
    top.removeFromRight (10);
    presetBtn.setBounds (top.removeFromRight (132).reduced (0, 6));

    // Main row
    auto mainRow = Rectangle<int> (m, 86, designW - 2 * m, 370);
    mapPanel = mainRow.removeFromLeft (742);
    mainRow.removeFromLeft (14);
    balPanel = mainRow.removeFromTop (168);
    mainRow.removeFromTop (14);
    reshapePanel = mainRow;

    auto mp = mapPanel.reduced (20, 16);
    auto mapHead = mp.removeFromTop (30);
    freezeBtn.setBounds (mapHead.removeFromRight (112));
    mapHead.removeFromRight (8);
    loopBtn.setBounds (mapHead.removeFromRight (90));
    mp.removeFromTop (10);
    map.setBounds (mp);

    auto bp = balPanel.reduced (20, 16);
    bp.removeFromTop (44);
    balance.setBounds (bp);

    auto rp = reshapePanel.reduced (14, 16);
    rp.removeFromTop (30);
    const int rw = rp.getWidth() / reshape.size();
    for (auto* k : reshape) k->setBounds (rp.removeFromLeft (rw).reduced (2, 0));

    // Control groups
    groups.clear();
    auto row = Rectangle<int> (m, 468, designW - 2 * m, 150);
    const int kw = 56;
    auto layoutGroup = [&] (const String& title, OwnedArray<Knob>& knobs, int extraW) -> Rectangle<int>
    {
        const int w = 24 + knobs.size() * kw + extraW;
        auto area = row.removeFromLeft (w);
        row.removeFromLeft (12);
        groups.push_back ({ title, area });
        auto inner = area.reduced (12, 10);
        inner.removeFromTop (24);
        for (auto* k : knobs) k->setBounds (inner.removeFromLeft (kw).reduced (1, 0));
        return inner;
    };
    layoutGroup ("PLAYBACK", playback, 0);
    auto toneExtra = layoutGroup ("TONE", tone, 140);
    toneExtra.removeFromLeft (10);
    formantKeepBtn.setBounds (toneExtra.removeFromTop (toneExtra.getHeight() / 2).reduced (0, 12));
    noisePitchBtn.setBounds (toneExtra.reduced (0, 12));
    layoutGroup ("AMP", amp, 0);
    layoutGroup ("GLOBAL", global, jmax (0, row.getWidth() - 24 - global.size() * kw));

    keyboard.setBounds (m, 630, designW - 2 * m, 78);
    keyboard.setKeyWidth ((float) keyboard.getWidth() / 52.0f);   // 52 white keys, A0 .. C8
    footer = { m + 4, 712, designW - 2 * m - 8, 44 };
}

void EditorContent::paint (Graphics& g)
{
    g.fillAll (colours::bg);
    auto frame = getLocalBounds().toFloat().reduced (4.0f);
    g.setColour (colours::frame.darker (0.2f));
    g.fillRoundedRectangle (frame, 16.0f);

    // Header
    {
        auto h = header.reduced (28, 0);
        Font title (FontOptions (36.0f, Font::bold));
        title.setExtraKerningFactor (0.16f);
        g.setFont (title);
        g.setColour (colours::teal);
        g.drawText ("SPECTRA", h.removeFromLeft (222), Justification::centredLeft, false);
        LookAndFeel::drawSectionTitle (g, "ADDITIVE RESYNTHESIS", h.withWidth (180), Justification::centredLeft, 10.5f);
        g.setColour (colours::panelEdge.withAlpha (0.6f));
        g.drawHorizontalLine (header.getBottom(), 16.0f, (float) designW - 16.0f);

        g.setColour (colours::panel);
        g.fillRoundedRectangle (infoBox.toFloat(), 8.0f);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (infoBox.toFloat().reduced (0.5f), 8.0f, 1.0f);
        g.setColour (colours::text);
        g.setFont (FontOptions (15.0f));
        g.drawFittedText (info, infoBox.reduced (12, 2), Justification::centredLeft, 1);
    }

    for (auto r : { mapPanel, balPanel, reshapePanel }) LookAndFeel::drawPanel (g, r.toFloat());
    LookAndFeel::drawSectionTitle (g, "PARTIAL MAP", mapPanel.reduced (22, 16).removeFromTop (30));
    {
        auto bh = balPanel.reduced (20, 16).removeFromTop (24);
        LookAndFeel::drawSectionTitle (g, "HARMONIC / NOISE BALANCE", bh);
        const String morphText = "A " + String::fromUTF8 ("\xe2\x86\x94") + " B  MORPH "
                               + String (roundToInt (proc.state.getRawParameterValue (param::morph)->load() * 100)) + "%";
        LookAndFeel::drawSectionTitle (g, proc.getPatch (1) != nullptr ? morphText : "B: NO SAMPLE", bh, Justification::centredRight);
        auto legend = balPanel.reduced (20, 16).withTrimmedTop (24).removeFromTop (18).removeFromRight (180);
        g.setFont (FontOptions (13.0f));
        g.setColour (colours::teal);
        g.fillRect (legend.getX(), legend.getCentreY() - 4, 8, 8);
        g.setColour (colours::textDim);
        g.drawText ("harmonic", legend.getX() + 12, legend.getY(), 80, legend.getHeight(), Justification::centredLeft);
        g.setColour (colours::pink);
        g.fillRect (legend.getX() + 100, legend.getCentreY() - 4, 8, 8);
        g.drawText ("noise", legend.getX() + 112, legend.getY(), 60, legend.getHeight(), Justification::centredLeft);
    }
    LookAndFeel::drawSectionTitle (g, "RESHAPE", reshapePanel.reduced (20, 16).removeFromTop (24));

    for (auto& gr : groups)
    {
        LookAndFeel::drawPanel (g, gr.area.toFloat());
        LookAndFeel::drawSectionTitle (g, gr.title, gr.area.reduced (14, 10).removeFromTop (20), Justification::centredLeft, 12.0f);
    }

    // Footer
    auto f = footer;
    auto st = f.removeFromRight (300);
    g.setFont (FontOptions (13.0f));
    g.setColour (colours::textDim);
    g.drawFittedText (status, st, Justification::centredRight, 2);
    f.removeFromRight (16);
    AttributedString as;
    as.append ("How it works: ", FontOptions (14.0f, Font::bold), colours::text);
    as.append ("splits the sound into hundreds of sine partials plus a noise layer, then rebuilds them with oscillators. "
               "Freeze a moment, stretch time without changing pitch, shift the formants, or morph between two sources.",
               FontOptions (14.0f), colours::textDim);
    as.setWordWrap (AttributedString::byWord);
    as.setJustification (Justification::centredLeft);
    as.draw (g, f.toFloat());
}

void EditorContent::showPresetMenu()
{
    PopupMenu factory;
    const auto names = SpectraProcessor::getFactoryPresetNames();
    for (int i = 0; i < names.size(); ++i) factory.addItem (100 + i, names[i]);

    PopupMenu m;
    m.addSectionHeader ("Factory (keeps your samples)");
    m.addSubMenu ("Factory presets", factory);
    const auto files = SpectraProcessor::getPresetFolder().findChildFiles (File::findFiles, false, "*.spectra");
    Array<File> sorted (files);
    sorted.sort();
    m.addSectionHeader ("Your presets");
    if (sorted.isEmpty()) m.addItem (-1, "(none saved yet)", false);
    for (int i = 0; i < sorted.size() && i < 500; ++i) m.addItem (1000 + i, sorted[i].getFileNameWithoutExtension());
    m.addSeparator();
    m.addItem (1, "Save preset...");
    m.addItem (2, "Open presets folder");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&presetBtn), [this, sorted] (int r)
    {
        if (r >= 100 && r < 1000) proc.applyFactoryPreset (r - 100);
        else if (r >= 1000 && r - 1000 < sorted.size()) proc.loadPreset (sorted[r - 1000]);
        else if (r == 2) SpectraProcessor::getPresetFolder().startAsProcess();
        else if (r == 1)
        {
            presetChooser = std::make_unique<FileChooser> ("Save preset", SpectraProcessor::getPresetFolder().getChildFile (proc.getPresetName() + ".spectra"), "*.spectra");
            presetChooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting,
                                        [this] (const FileChooser& fc)
                                        {
                                            auto f = fc.getResult();
                                            if (f == File()) return;
                                            proc.savePreset (f.withFileExtension (".spectra"));
                                        });
        }
    });
}

void EditorContent::refresh()
{
    const String presetText = proc.getPresetName() + String::fromUTF8 ("  \xe2\x96\xbe");
    if (presetBtn.getButtonText() != presetText) presetBtn.setButtonText (presetText);
    slotA.refresh();
    slotB.refresh();
    map.refresh();
    balance.refresh();

    String newInfo;
    if (auto pt = proc.getPatch (0))
    {
        const Model& md = *pt->model;
        const int rootOverride = (int) proc.state.getRawParameterValue (param::root)->load();
        if (rootOverride > 0)
            newInfo << MidiMessage::getMidiNoteName (rootOverride, true, true, 5) << " (set)";
        else if (md.pitched)
            newInfo << MidiMessage::getMidiNoteName (roundToInt (pt->rootMidi()), true, true, 5) << "  " << String (md.f0, 1) << " Hz";
        else
            newInfo << "no pitch (C4)";
        newInfo << dot << md.maxSlots() << " partials" << dot << String (md.sampleRate / 1000.0, 1) << " kHz";
    }
    else
        newInfo = proc.isLoading (0) ? "Analysing..." : "No sample loaded";

    int voices = 0;
    for (auto& t : proc.voiceTimes) voices += t.load() >= 0.0f ? 1 : 0;
    String newStatus = "CPU " + String (roundToInt (proc.cpuLoad.load() * 100.0f)) + " %" + dot + String (voices) + (voices == 1 ? " voice" : " voices");
    const String err = proc.getLastError();
    if (err.isNotEmpty()) newStatus = err;
    if (newInfo != info || newStatus != status)
    {
        info = newInfo;
        status = newStatus;
        repaint (infoBox);
        repaint (footer);
    }
    repaint (balPanel.withHeight (44));   // morph % label
}

// =================================================================== editor
SpectraEditor::SpectraEditor (SpectraProcessor& p)
    : AudioProcessorEditor (p), proc (p), content (p)
{
    setLookAndFeel (&laf);
    content.setLookAndFeel (&laf);
    addAndMakeVisible (content);

    const double aspect = (double) EditorContent::designW / EditorContent::designH;
    setResizable (true, true);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio (aspect);
        c->setSizeLimits (EditorContent::designW / 2, EditorContent::designH / 2, EditorContent::designW * 2, EditorContent::designH * 2);
    }

    // Start at the last used size, or one that fits comfortably on the screen.
    int w = proc.uiWidth.load();
    if (w <= 0)
    {
        w = EditorContent::designW;
        if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay())
        {
            const auto area = d->userBounds;
            w = jmin (w, (int) (area.getWidth() * 0.9), (int) (area.getHeight() * 0.82 * aspect));
        }
    }
    w = jlimit (EditorContent::designW / 2, EditorContent::designW * 2, w);
    setSize (w, roundToInt (w / aspect));
    startTimerHz (30);
}

SpectraEditor::~SpectraEditor()
{
    content.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void SpectraEditor::paint (Graphics& g)
{
    g.fillAll (colours::bg);
}

void SpectraEditor::resized()
{
    const float scale = (float) getWidth() / (float) EditorContent::designW;
    content.setTransform (AffineTransform::scale (scale));
    content.setBounds (0, 0, EditorContent::designW, EditorContent::designH);
    proc.uiWidth.store (getWidth());
}

void SpectraEditor::timerCallback()
{
    content.refresh();
}
}
