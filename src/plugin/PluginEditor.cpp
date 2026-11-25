#include "PluginEditor.h"
#include "ui/Tooltips.h"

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
    presetBtn.setTooltip ("Presets: click for the list.\nFactory presets change the settings and keep your samples. Your own presets (Save preset...) include both samples and all settings.");
    presetBtn.onClick = [this] { showPresetMenu(); };
    for (auto* b : { &prevPresetBtn, &nextPresetBtn }) addAndMakeVisible (b);
    prevPresetBtn.getProperties().set ("arrow", -1);
    nextPresetBtn.getProperties().set ("arrow", 1);
    prevPresetBtn.onClick = [this] { proc.stepPreset (-1); };
    prevPresetBtn.setTooltip ("Previous preset");
    nextPresetBtn.setTooltip ("Next preset (factory presets first, then your own)");
    nextPresetBtn.onClick = [this] { proc.stepPreset (+1); };

    for (auto* b : { &freezeBtn, &loopBtn })
    {
        b->setClickingTogglesState (true);
        b->getProperties().set ("caps", true);
    }
    freezeBtn.setTooltip ("Freeze: holds the sound at the Position marker for as long as you hold the key.\nTip: drag on the map while frozen to scan through the sound.");
    loopBtn.setTooltip ("Loop: repeats the part between Loop Start and Loop End while a key is held, crossfaded partial by partial.\nTip: right-click the map to set the loop points.");
    formantKeepBtn.setTooltip ("Formant preserve: keeps the body / vowel of the sound in place when you play far from the root note, so high notes do not sound like chipmunks.");
    noisePitchBtn.setTooltip ("Noise follows pitch: transposes the noise layer (breath, bow, air) with the keys. Off keeps the noise the same on every note. Always on for unpitched sounds.");
    freezeAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::freeze, freezeBtn);
    loopAtt   = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::loop, loopBtn);
    keepAtt   = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::formantKeep, formantKeepBtn);
    noiseAtt  = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::noisePitch, noisePitchBtn);

    knob (param::morph, "Morph", reshape);
    knob (param::rootB, "B Root", reshape);
    knob (param::tuneB, "B Tune", reshape);
    knob (param::speed, "Stretch", reshape);
    knob (param::formant, "Formant", reshape);
    knob (param::inharm, "Inharm.", reshape);
    knob (param::partials, "Partials", reshape);
    knob (param::blur, "Blur", reshape);

    knob (param::posStart, "Position", playback);
    knob (param::loopStart, "Loop Start", playback);
    knob (param::loopEnd, "Loop End", playback);
    knob (param::loopFade, "X-Fade", playback);

    knob (param::balance, "Harm/Noise", tone);
    knob (param::transient, "Transient", tone);

    knob (param::attack, "Attack", amp);
    knob (param::decay, "Decay", amp);
    knob (param::sustain, "Sustain", amp);
    knob (param::release, "Release", amp);
    knob (param::velSens, "Velocity", amp);

    knob (param::root, "Root", global);
    knob (param::glide, "Glide", global);
    knob (param::bendRange, "Bend", global);
    knob (param::quality, "Quality", global);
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

    addAndMakeVisible (logoHotspot);
    infoHotspot.setTooltip ("Detected root note and frequency of sample A, number of partials found, and the sample rate it was analysed at.");
    addAndMakeVisible (infoHotspot);
    balance.setTooltip ("Harmonic / noise balance: one bar per harmonic (or frequency band for unpitched sounds). Teal = sine partials, pink = noise. It follows the newest playing note, or shows the whole sound when idle.");
    map.setTooltip ("Partial map: time left to right, pitch bottom to top, brightness = level, pink haze = noise layer. Teal lines are playing notes.\nClick or drag: set the start position. Right-click: loop points. Drop a file here to load it as A.");
    logoHotspot.setTooltip ("About SPECTRA: version, credits and quick tips.");
    logoHotspot.onClick = [this] { about.show(); };
    addChildComponent (about);

    setSize (designW, designH);
}

EditorContent::~EditorContent() = default;

Knob* EditorContent::knob (const char* id, const String& title, OwnedArray<Knob>& into)
{
    auto* k = into.add (new Knob (proc.state, id, title));
    k->setTooltip (tooltipFor (id));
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
    nextPresetBtn.setBounds (top.removeFromRight (28).reduced (0, 8));
    top.removeFromRight (2);
    presetBtn.setBounds (top.removeFromRight (128).reduced (0, 6));
    top.removeFromRight (2);
    prevPresetBtn.setBounds (top.removeFromRight (28).reduced (0, 8));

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
    logoHotspot.setBounds (header.getX() + 24, header.getY() + 12, 196, header.getHeight() - 24);
    infoHotspot.setBounds (infoBox);
    about.setBounds (getLocalBounds());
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
        // Logo, with version and vendor underneath (click the logo for the About page).
        auto logo = h.removeFromLeft (230);
        g.drawText ("SPECTRA", logo.withTrimmedBottom (18), Justification::centredLeft, false);
        Font small { FontOptions (11.0f) };
        small.setExtraKerningFactor (0.08f);
        g.setFont (small);
        g.setColour (colours::textDim);
        g.drawText ("v" SPECTRA_VERSION "   " SPECTRA_VENDOR, logo.withTrimmedTop (logo.getHeight() - 22).translated (2, -4),
                    Justification::centredLeft, true);
        if (logoHotspot.isMouseOver())
        {
            g.setColour (colours::teal.withAlpha (0.6f));
            g.fillRect (logoHotspot.getBounds().getX() + 2, logoHotspot.getBounds().getBottom() - 1, 168, 2);
        }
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
    const auto sorted = SpectraProcessor::getUserPresets();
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
    repaint (logoHotspot.getBounds());     // hover underline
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
