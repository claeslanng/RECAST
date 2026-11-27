#include "PluginEditor.h"
#include "ui/Tooltips.h"

namespace recast
{
using namespace juce;
using namespace ui;

static const String dot = String::fromUTF8 ("  \xc2\xb7  ");

static void setParamValue (RecastProcessor& proc, const char* id, float value)
{
    if (auto* prm = proc.state.getParameter (id))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 (value));
        prm->endChangeGesture();
    }
}

// =================================================================== content
EditorContent::EditorContent (RecastProcessor& p)
    : proc (p), slotA (p, 0), slotB (p, 1), map (p), balance (p),
      keyboard (p.keyboardState, MidiKeyboardComponent::horizontalKeyboard)
{
    for (auto* c : std::initializer_list<Component*> { &slotA, &slotB, &map, &balance, &freezeBtn, &loopBtn,
                                                       &formantKeepBtn, &noisePitchBtn, &keyboard, &presetBtn,
                                                       &prevPresetBtn, &nextPresetBtn, &undoBtn, &redoBtn, &swapBtn,
                                                       &focusA, &focusB, &findLoopBtn, &snapBtn, &polyBtn, &monoBtn, &skinBtn })
        addAndMakeVisible (c);

    // ---- header
    presetBtn.setTooltip ("Presets: click for the list (Init first, then A-Z).\nFactory presets change the settings and keep your samples. Your own presets (Save preset...) include both samples and all settings.");
    presetBtn.onClick = [this] { showPresetMenu(); };
    prevPresetBtn.getProperties().set ("arrow", -1);
    nextPresetBtn.getProperties().set ("arrow", 1);
    prevPresetBtn.onClick = [this] { proc.stepPreset (-1); };
    nextPresetBtn.onClick = [this] { proc.stepPreset (+1); };
    prevPresetBtn.setTooltip ("Previous preset");
    nextPresetBtn.setTooltip ("Next preset (factory presets first, then your own, alphabetically)");

    undoBtn.getProperties().set ("arrow", 2);
    redoBtn.getProperties().set ("arrow", 3);
    undoBtn.onClick = [this] { proc.undo(); };
    redoBtn.onClick = [this] { proc.redo(); };
    undoBtn.setTooltip ("Undo the last change: knobs, buttons, presets and loaded samples (Ctrl+Z).");
    redoBtn.setTooltip ("Redo what you just undid (Ctrl+Y).");

    swapBtn.getProperties().set ("arrow", 4);
    swapBtn.onClick = [this] { proc.swapSlots(); };
    swapBtn.setTooltip ("Swap A and B: B becomes the main sound and A the morph target. Click again to swap back.\nNotes you are holding keep playing.");

    // ---- partial map
    for (auto* b : { &freezeBtn, &loopBtn, &findLoopBtn, &snapBtn, &focusA, &focusB, &polyBtn, &monoBtn })
        b->getProperties().set ("caps", true);
    freezeBtn.setClickingTogglesState (true);
    loopBtn.setClickingTogglesState (true);
    snapBtn.setClickingTogglesState (true);
    freezeBtn.setTooltip ("Freeze: holds the sound at the Position marker for as long as you hold the key.\nTip: drag on the map while frozen to scan through the sound.");
    loopBtn.setTooltip ("Loop: repeats the part between Loop Start and Loop End while a key is held, crossfaded partial by partial.\nTip: click FIND for automatic loop points, or right-click the map to set them by hand.");
    focusA.setTooltip ("Show sample A on the partial map and balance view.");
    focusB.setTooltip ("Show sample B (the morph target) on the partial map and balance view.");
    focusA.onClick = [this] { setFocus (0); };
    focusB.onClick = [this] { setFocus (1); };

    findLoopBtn.setTooltip ("Find loop: searches the sustained part of sample A for the loop start and end that sound the most alike, so held notes loop seamlessly. Turns Loop on.");
    findLoopBtn.onClick = [this] { proc.findLoop(); };
    snapBtn.setTooltip ("Snap loop points: wherever you set Loop Start / End, RECAST moves them slightly to nearby moments that match (level, tone and vibrato position), so the loop doesn't bump or tick. The map shows the snapped loop; dashed lines mark your knob positions.");

    // ---- voice mode
    polyBtn.setRadioGroupId (101);
    monoBtn.setRadioGroupId (101);
    polyBtn.setTooltip ("Poly: up to 16 notes at once, for chords (strings, keys, pads).");
    monoBtn.setTooltip ("Mono: one note at a time with legato. Overlapping notes slide with Glide and don't restart the envelope; releasing a key returns to the previous held note. For leads and basses.");
    polyBtn.onClick = [this] { setParamValue (proc, param::voiceMode, 0.0f); };
    monoBtn.onClick = [this] { setParamValue (proc, param::voiceMode, 1.0f); };

    formantKeepBtn.setTooltip ("Formant preserve: keeps the body / vowel of the sound in place when you play far from the root note, so high notes do not sound like chipmunks.");
    noisePitchBtn.setTooltip ("Noise follows pitch: transposes the noise layer (breath, bow, air) with the keys. Off keeps the noise the same on every note. Always on for unpitched sounds.");
    freezeAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::freeze, freezeBtn);
    loopAtt   = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::loop, loopBtn);
    keepAtt   = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::formantKeep, formantKeepBtn);
    noiseAtt  = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::noisePitch, noisePitchBtn);
    snapAtt   = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.state, param::loopSnap, snapBtn);

    // ---- knobs
    knob (param::morph, "Morph", reshape, 52);
    knob (param::rootB, "B Root", reshape, 52);
    knob (param::tuneB, "B Tune", reshape, 52);
    knob (param::speed, "Stretch", reshape, 52);
    knob (param::formant, "Formant", reshape, 52);
    knob (param::inharm, "Inharm.", reshape, 52);
    knob (param::partials, "Partials", reshape, 52);
    knob (param::blur, "Blur", reshape, 52);

    knob (param::posStart, "Position", playback);
    knob (param::loopStart, "Loop In", playback);
    knob (param::loopEnd, "Loop Out", playback);
    knob (param::loopFade, "X-Fade", playback);

    knob (param::balance, "Balance", tone);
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
    keyboard.setScrollButtonsVisible (false);
    keyboard.setWantsKeyboardFocus (false);

    skinBtn.setTooltip ("Skin: change the colour scheme (Midnight, Ember, Arctic). Applies to all RECAST windows and is remembered.");
    skinBtn.onClick = [this] { showSkinMenu(); };

    addAndMakeVisible (logoHotspot);
    infoHotspot.setTooltip ("Detected root note and frequency of sample A, number of partials found, and the sample rate it was analysed at.");
    addAndMakeVisible (infoHotspot);
    balance.setTooltip ("Harmonic / noise balance: one bar per harmonic (or frequency band for unpitched sounds). Accent colour = sine partials, second colour = noise. It follows the newest playing note, or shows the whole sound when idle.");
    map.setTooltip ("Partial map: time left to right, pitch bottom to top, brightness = level, coloured haze = noise layer. Vertical lines are playing notes.\nClick or drag: start position. Right-click: loop points or automatic loop. Drop a file here to load it into the shown slot (A or B).");
    logoHotspot.setTooltip ("About RECAST: version, credits and quick tips.");
    logoHotspot.onClick = [this] { about.show(); };
    addChildComponent (about);

    addMouseListener (this, true);   // see every click, for undo
    applySkinColours();
    setFocus (0);
    setSize (designW, designH);
}

EditorContent::~EditorContent() = default;

Knob* EditorContent::knob (const char* id, const String& title, OwnedArray<Knob>& into, int maxDial)
{
    auto* k = into.add (new Knob (proc.state, id, title, maxDial));
    k->setTooltip (tooltipFor (id));
    addAndMakeVisible (k);
    return k;
}

void EditorContent::applySkinColours()
{
    keyboard.setColour (MidiKeyboardComponent::whiteNoteColourId, colours::whiteKey);
    keyboard.setColour (MidiKeyboardComponent::blackNoteColourId, colours::blackKey);
    keyboard.setColour (MidiKeyboardComponent::keySeparatorLineColourId, colours::keyLine);
    keyboard.setColour (MidiKeyboardComponent::keyDownOverlayColourId, colours::teal);
    keyboard.setColour (MidiKeyboardComponent::mouseOverKeyOverlayColourId, colours::teal.withAlpha (0.3f));
    keyboard.setColour (MidiKeyboardComponent::shadowColourId, Colours::transparentBlack);
    keyboard.setColour (MidiKeyboardComponent::textLabelColourId, colours::blackKey.withAlpha (0.6f));
    map.invalidate();
    skinBtn.setButtonText ("Skin: " + Skins::names()[Skins::current()] + String::fromUTF8 ("  \xe2\x96\xbe"));
    repaint();
}

void EditorContent::setFocus (int slot)
{
    focus = slot;
    focusA.setToggleState (slot == 0, dontSendNotification);
    focusB.setToggleState (slot == 1, dontSendNotification);
    map.setFocus (slot);
    balance.setFocus (slot);
    repaint (mapPanel);
}

void EditorContent::mouseDown (const MouseEvent&)
{
    mouseIsDown = true;
    lastInteraction = Time::getMillisecondCounter();
}

void EditorContent::mouseUp (const MouseEvent&)
{
    mouseIsDown = false;
    lastInteraction = Time::getMillisecondCounter();
}

bool EditorContent::keyPressed (const KeyPress& k)
{
    if (k == KeyPress ('z', ModifierKeys::commandModifier, 0)) { proc.undo(); return true; }
    if (k == KeyPress ('y', ModifierKeys::commandModifier, 0)
        || k == KeyPress ('z', ModifierKeys::commandModifier | ModifierKeys::shiftModifier, 0)) { proc.redo(); return true; }
    return false;
}

void EditorContent::resized()
{
    const int m = 16;
    header = { 0, 0, designW, 76 };
    auto top = header.reduced (m + 8, 14);
    infoBox = top.removeFromRight (236);
    top.removeFromRight (10);
    slotB.setBounds (top.removeFromRight (170));
    top.removeFromRight (4);
    swapBtn.setBounds (top.removeFromRight (32).reduced (0, 8));
    top.removeFromRight (4);
    slotA.setBounds (top.removeFromRight (188));
    top.removeFromRight (14);
    nextPresetBtn.setBounds (top.removeFromRight (28).reduced (0, 8));
    top.removeFromRight (2);
    presetBtn.setBounds (top.removeFromRight (128).reduced (0, 6));
    top.removeFromRight (2);
    prevPresetBtn.setBounds (top.removeFromRight (28).reduced (0, 8));
    top.removeFromRight (14);
    redoBtn.setBounds (top.removeFromRight (32).reduced (0, 8));
    top.removeFromRight (4);
    undoBtn.setBounds (top.removeFromRight (32).reduced (0, 8));

    // Main row: partial map | balance + reshape
    auto mainRow = Rectangle<int> (m, 86, designW - 2 * m, 370);
    auto right = mainRow.removeFromRight (440);
    mainRow.removeFromRight (14);
    mapPanel = mainRow;
    balPanel = right.removeFromTop (132);
    right.removeFromTop (12);
    reshapePanel = right;

    auto mp = mapPanel.reduced (20, 16);
    auto mapHead = mp.removeFromTop (30);
    freezeBtn.setBounds (mapHead.removeFromRight (106));
    mapHead.removeFromRight (8);
    loopBtn.setBounds (mapHead.removeFromRight (86));
    mapHead.removeFromLeft (130);   // "PARTIAL MAP" title
    focusA.setBounds (mapHead.removeFromLeft (34).reduced (0, 3));
    mapHead.removeFromLeft (4);
    focusB.setBounds (mapHead.removeFromLeft (34).reduced (0, 3));
    mp.removeFromTop (10);
    map.setBounds (mp);

    auto bp = balPanel.reduced (20, 14);
    bp.removeFromTop (40);
    balance.setBounds (bp);

    auto rp = reshapePanel.reduced (16, 14);
    rp.removeFromTop (26);
    const int rowH = rp.getHeight() / 2, colW = rp.getWidth() / 4;
    for (int i = 0; i < reshape.size(); ++i)
        reshape[i]->setBounds (rp.getX() + (i % 4) * colW, rp.getY() + (i / 4) * rowH, colW, rowH);

    // Control groups
    groups.clear();
    auto row = Rectangle<int> (m, 468, designW - 2 * m, 152);
    const int kw = 55;
    auto layoutGroup = [&] (const String& title, OwnedArray<Knob>& knobs, int extraW) -> Rectangle<int>
    {
        const int w = 24 + knobs.size() * kw + extraW;
        auto area = row.removeFromLeft (w);
        row.removeFromLeft (8);
        groups.push_back ({ title, area });
        auto inner = area.reduced (12, 10);
        inner.removeFromTop (22);
        for (auto* k : knobs) k->setBounds (inner.removeFromLeft (kw));
        return inner;
    };
    loopTools = layoutGroup ("PLAYBACK", playback, 64);
    {
        auto t = loopTools.reduced (4, 0).withTrimmedLeft (6);
        t = t.withSizeKeepingCentre (t.getWidth(), 66);
        findLoopBtn.setBounds (t.removeFromTop (30));
        t.removeFromTop (6);
        snapBtn.setBounds (t.removeFromTop (30));
    }
    auto toneExtra = layoutGroup ("TONE", tone, 124);
    toneExtra.removeFromLeft (10);
    formantKeepBtn.setBounds (toneExtra.removeFromTop (toneExtra.getHeight() / 2).reduced (0, 6));
    noisePitchBtn.setBounds (toneExtra.reduced (0, 6));
    layoutGroup ("AMP", amp, 0);
    modeArea = layoutGroup ("GLOBAL", global, jmax (0, row.getWidth() - 24 - global.size() * kw));
    {
        auto t = modeArea.reduced (6, 0).withTrimmedLeft (4);
        t = t.withSizeKeepingCentre (jmin (t.getWidth(), 76), 66);
        polyBtn.setBounds (t.removeFromTop (30));
        t.removeFromTop (6);
        monoBtn.setBounds (t.removeFromTop (30));
    }

    keyboard.setBounds (m, 632, designW - 2 * m, 76);
    keyboard.setKeyWidth ((float) keyboard.getWidth() / 52.0f);   // 52 white keys, A0 .. C8
    footer = { m + 4, 712, designW - 2 * m - 8, 44 };
    skinBtn.setBounds (footer.getRight() - 300 - 150, footer.getY() + 9, 140, 26);
    logoHotspot.setBounds (header.getX() + 24, header.getY() + 12, 196, header.getHeight() - 24);
    infoHotspot.setBounds (infoBox);
    about.setBounds (getLocalBounds());
}

void EditorContent::paint (Graphics& g)
{
    g.fillAll (colours::bg);
    auto frame = getLocalBounds().toFloat().reduced (4.0f);
    g.setColour (colours::frame.interpolatedWith (colours::bg, 0.5f));
    g.fillRoundedRectangle (frame, 16.0f);

    // Header: logo with version and vendor underneath (click the logo for the About page).
    {
        auto h = header.reduced (28, 0);
        Font title { FontOptions (36.0f, Font::bold) };
        title.setExtraKerningFactor (0.16f);
        g.setFont (title);
        g.setColour (colours::teal);
        auto logo = h.removeFromLeft (230);
        g.drawText ("RECAST", logo.withTrimmedBottom (18), Justification::centredLeft, false);
        Font small { FontOptions (11.0f) };
        small.setExtraKerningFactor (0.08f);
        g.setFont (small);
        g.setColour (colours::textDim);
        g.drawText ("v" RECAST_VERSION "   " RECAST_VENDOR, logo.withTrimmedTop (logo.getHeight() - 22).translated (2, -4),
                    Justification::centredLeft, true);
        if (logoHotspot.isMouseOver())
        {
            g.setColour (colours::teal.withAlpha (0.6f));
            g.fillRect (logoHotspot.getBounds().getX() + 2, logoHotspot.getBounds().getBottom() - 1, 150, 2);
        }
        g.setColour (colours::panelEdge.withAlpha (0.6f));
        g.drawHorizontalLine (header.getBottom(), 16.0f, (float) designW - 16.0f);

        g.setColour (colours::panel);
        g.fillRoundedRectangle (infoBox.toFloat(), 8.0f);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (infoBox.toFloat().reduced (0.5f), 8.0f, 1.0f);
        g.setColour (colours::text);
        g.setFont (FontOptions (14.0f));
        g.drawFittedText (info, infoBox.reduced (12, 2), Justification::centredLeft, 1);
    }

    for (auto r : { mapPanel, balPanel, reshapePanel }) LookAndFeel::drawPanel (g, r.toFloat());
    LookAndFeel::drawSectionTitle (g, "PARTIAL MAP", mapPanel.reduced (22, 16).removeFromTop (30));
    {
        auto bh = balPanel.reduced (20, 14).removeFromTop (22);
        LookAndFeel::drawSectionTitle (g, String ("HARMONIC / NOISE BALANCE") + (focus == 1 ? "  (B)" : ""), bh);
        const String morphText = "A " + String::fromUTF8 ("\xe2\x86\x94") + " B  MORPH "
                               + String (roundToInt (proc.state.getRawParameterValue (param::morph)->load() * 100)) + "%";
        LookAndFeel::drawSectionTitle (g, proc.getPatch (1) != nullptr ? morphText : "B: NO SAMPLE", bh, Justification::centredRight);
        auto legend = balPanel.reduced (20, 14).withTrimmedTop (22).removeFromTop (16).removeFromRight (170);
        g.setFont (FontOptions (12.5f));
        g.setColour (colours::teal);
        g.fillRect (legend.getX(), legend.getCentreY() - 4, 8, 8);
        g.setColour (colours::textDim);
        g.drawText ("harmonic", legend.getX() + 12, legend.getY(), 80, legend.getHeight(), Justification::centredLeft);
        g.setColour (colours::pink);
        g.fillRect (legend.getX() + 96, legend.getCentreY() - 4, 8, 8);
        g.drawText ("noise", legend.getX() + 108, legend.getY(), 60, legend.getHeight(), Justification::centredLeft);
    }
    LookAndFeel::drawSectionTitle (g, "RESHAPE", reshapePanel.reduced (20, 14).removeFromTop (22));

    for (auto& gr : groups)
    {
        LookAndFeel::drawPanel (g, gr.area.toFloat());
        LookAndFeel::drawSectionTitle (g, gr.title, gr.area.reduced (14, 10).removeFromTop (20), Justification::centredLeft, 12.0f);
    }
    // Small captions above the tool buttons
    LookAndFeel::drawSectionTitle (g, "LOOP", findLoopBtn.getBounds().translated (0, -20).withHeight (18), Justification::centred, 10.0f);
    LookAndFeel::drawSectionTitle (g, "VOICES", polyBtn.getBounds().translated (0, -20).withHeight (18), Justification::centred, 10.0f);

    // Footer
    auto f = footer;
    auto st = f.removeFromRight (300);
    g.setFont (FontOptions (13.0f));
    g.setColour (colours::textDim);
    g.drawFittedText (status, st, Justification::centredRight, 2);
    f.removeFromRight (170);   // skin button
    AttributedString as;
    as.append ("How it works: ", FontOptions (13.5f, Font::bold), colours::text);
    as.append ("splits the sound into hundreds of sine partials plus a noise layer, then rebuilds them with oscillators. "
               "Freeze a moment, stretch time without changing pitch, shift the formants, or morph between two sources.",
               FontOptions (13.5f), colours::textDim);
    as.setWordWrap (AttributedString::byWord);
    as.setJustification (Justification::centredLeft);
    as.draw (g, f.toFloat());
}

void EditorContent::showPresetMenu()
{
    PopupMenu factory;
    const auto names = RecastProcessor::getFactoryPresetNames();
    for (int i = 0; i < names.size(); ++i) factory.addItem (100 + i, names[i], true, proc.getPresetName() == names[i]);

    PopupMenu m;
    m.addSectionHeader ("Factory (keeps your samples)");
    m.addSubMenu ("Factory presets", factory);
    const auto sorted = RecastProcessor::getUserPresets();
    m.addSectionHeader ("Your presets");
    if (sorted.isEmpty()) m.addItem (-1, "(none saved yet)", false);
    for (int i = 0; i < sorted.size() && i < 500; ++i)
        m.addItem (1000 + i, sorted[i].getFileNameWithoutExtension(), true, proc.getPresetName() == sorted[i].getFileNameWithoutExtension());
    m.addSeparator();
    m.addItem (1, "Save preset...");
    m.addItem (2, "Open presets folder");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&presetBtn), [this, sorted] (int r)
    {
        lastInteraction = Time::getMillisecondCounter();
        if (r >= 100 && r < 1000) proc.applyFactoryPreset (r - 100);
        else if (r >= 1000 && r - 1000 < sorted.size()) proc.loadPreset (sorted[r - 1000]);
        else if (r == 2) RecastProcessor::getPresetFolder().startAsProcess();
        else if (r == 1)
        {
            presetChooser = std::make_unique<FileChooser> ("Save preset", RecastProcessor::getPresetFolder().getChildFile (proc.getPresetName() + ".recast"), "*.recast");
            presetChooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting,
                                        [this] (const FileChooser& fc)
                                        {
                                            auto f = fc.getResult();
                                            if (f == File()) return;
                                            proc.savePreset (f.withFileExtension (".recast"));
                                        });
        }
    });
}

void EditorContent::showSkinMenu()
{
    PopupMenu m;
    const auto names = Skins::names();
    for (int i = 0; i < names.size(); ++i) m.addItem (1 + i, names[i], true, i == Skins::current());
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&skinBtn), [this] (int r)
    {
        if (r <= 0) return;
        Skins::apply (r - 1);
        if (onSkinChanged) onSkinChanged();
        applySkinColours();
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

    // Undo: record once the mouse is released; parameter changes count only if the user made them.
    if (! mouseIsDown)
        proc.recordUndoPoint (Time::getMillisecondCounter() - lastInteraction < 2000);
    undoBtn.setEnabled (proc.canUndo());
    redoBtn.setEnabled (proc.canRedo());
    swapBtn.setEnabled (proc.getPatch (0) != nullptr || proc.getPatch (1) != nullptr);
    findLoopBtn.setEnabled (proc.getPatch (0) != nullptr);
    const bool mono = proc.state.getRawParameterValue (param::voiceMode)->load() > 0.5f;
    polyBtn.setToggleState (! mono, dontSendNotification);
    monoBtn.setToggleState (mono, dontSendNotification);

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
    String newStatus = "CPU " + String (roundToInt (proc.cpuLoad.load() * 100.0f)) + " %" + dot + String (voices) + (voices == 1 ? " voice" : " voices")
                     + dot + (mono ? "mono" : "poly");
    const String err = proc.getLastError();
    if (err.isNotEmpty()) newStatus = err;
    if (newInfo != info || newStatus != status)
    {
        info = newInfo;
        status = newStatus;
        repaint (infoBox);
        repaint (footer);
    }
    repaint (balPanel.withHeight (40));   // morph % label
    repaint (logoHotspot.getBounds());     // hover underline
}

// =================================================================== editor
RecastEditor::RecastEditor (RecastProcessor& p)
    : AudioProcessorEditor (p), proc (p), content (p)
{
    setLookAndFeel (&laf);
    content.setLookAndFeel (&laf);
    content.onSkinChanged = [this] { laf.refreshColours(); repaint(); };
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

RecastEditor::~RecastEditor()
{
    content.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void RecastEditor::paint (Graphics& g)
{
    g.fillAll (colours::bg);
}

void RecastEditor::resized()
{
    const float scale = (float) getWidth() / (float) EditorContent::designW;
    content.setTransform (AffineTransform::scale (scale));
    content.setBounds (0, 0, EditorContent::designW, EditorContent::designH);
    proc.uiWidth.store (getWidth());
}

void RecastEditor::timerCallback()
{
    content.refresh();
}
}
