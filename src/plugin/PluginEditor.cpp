#include "PluginEditor.h"

namespace spectra
{
using namespace juce;

static const Colour bg (0xff111316), panel (0xff191c20), teal (0xff5ee0c8), pink (0xffff6fa8), textDim (0xff8a9099);

static bool isAudioFile (const String& f)
{
    return f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".aif") || f.endsWithIgnoreCase (".aiff")
        || f.endsWithIgnoreCase (".flac");
}

SpectraEditor::SpectraEditor (SpectraProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      keyboard (p.keyboardState, MidiKeyboardComponent::horizontalKeyboard)
{
    addAndMakeVisible (loadButton);
    loadButton.onClick = [this] { openLoadDialog(); };
    addAndMakeVisible (keyboard);
    keyboard.setAvailableRange (24, 108);
    keyboard.setOctaveForMiddleC (5);   // FL Studio naming
    const std::pair<const char*, const char*> knobDefs[] = {
        { param::attack, "Attack" }, { param::decay, "Decay" }, { param::sustain, "Sustain" }, { param::release, "Release" },
        { param::velSens, "Velocity" }, { param::glide, "Glide" }, { param::bendRange, "Bend" }, { param::partials, "Partials" },
        { param::quality, "Quality" }, { param::balance, "Harm/Noise" }, { param::transient, "Transient" },
        { param::gain, "Output" } };
    for (auto& [id, title] : knobDefs)
        addAndMakeVisible (knobs.add (new ui::Knob (proc.state, id, title)));
    setResizable (true, true);
    setResizeLimits (700, 420, 2400, 1400);
    setSize (980, 520);
    startTimerHz (20);
}

SpectraEditor::~SpectraEditor() = default;

void SpectraEditor::openLoadDialog()
{
    chooser = std::make_unique<FileChooser> ("Load a sample", File(), "*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [this] (const FileChooser& fc)
                          {
                              if (fc.getResult().existsAsFile())
                                  proc.loadSample (0, fc.getResult());
                          });
}

bool SpectraEditor::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files) if (isAudioFile (f)) return true;
    return false;
}

void SpectraEditor::filesDropped (const StringArray& files, int, int)
{
    dragOver = false;
    for (auto& f : files)
        if (isAudioFile (f)) { proc.loadSample (0, File (f)); break; }
    repaint();
}

void SpectraEditor::timerCallback()
{
    String name, note, err = proc.getLastError();
    if (auto pt = proc.getPatch (0))
    {
        name = pt->name;
        if (pt->model->pitched)
            note = MidiMessage::getMidiNoteName (roundToInt (pt->rootMidi()), true, true, 5)
                 + "  (" + String (pt->model->f0, 1) + " Hz)  -  " + String (pt->model->maxSlots()) + " partials";
        else
            note = "no clear pitch - using C4 (130.8 Hz), noise layer leads";
    }
    const bool loading = proc.isLoading (0);
    if (name != shownName || note != shownNote || err != shownError || loading != shownLoading)
    {
        shownName = name; shownNote = note; shownError = err; shownLoading = loading;
        repaint();
    }
}

void SpectraEditor::paint (Graphics& g)
{
    g.fillAll (bg);
    auto r = getLocalBounds().reduced (16);

    auto header = r.removeFromTop (40);
    g.setColour (teal);
    g.setFont (FontOptions (28.0f, Font::bold));
    g.drawText ("SPECTRA", header.removeFromLeft (180), Justification::centredLeft);
    g.setColour (textDim);
    g.setFont (FontOptions (13.0f));
    g.drawText ("ADDITIVE RESYNTHESIS  -  milestone 3 (playable synth)", header, Justification::centredLeft);

    g.setColour (panel);
    g.fillRoundedRectangle (dropArea.toFloat(), 8.0f);
    g.setColour (dragOver ? teal : Colour (0xff2a2f36));
    g.drawRoundedRectangle (dropArea.toFloat().reduced (1.0f), 8.0f, dragOver ? 2.0f : 1.0f);

    auto text = dropArea.reduced (20);
    g.setFont (FontOptions (20.0f, Font::bold));
    g.setColour (Colours::white);
    if (shownLoading)
        g.drawText ("Analysing...", text.removeFromTop (30), Justification::centredLeft);
    else if (shownName.isEmpty())
        g.drawText ("Drop a WAV / AIFF / FLAC here, or click Load sample", text.removeFromTop (30), Justification::centredLeft);
    else
        g.drawText (shownName, text.removeFromTop (30), Justification::centredLeft);

    g.setFont (FontOptions (15.0f));
    g.setColour (teal);
    if (shownNote.isNotEmpty())
        g.drawText ("Detected note: " + shownNote, text.removeFromTop (24), Justification::centredLeft);
    if (shownError.isNotEmpty())
    {
        g.setColour (pink);
        g.drawText (shownError, text.removeFromTop (24), Justification::centredLeft);
    }
}

void SpectraEditor::resized()
{
    auto r = getLocalBounds().reduced (16);
    r.removeFromTop (48);
    keyboard.setBounds (r.removeFromBottom (90));
    r.removeFromBottom (12);
    auto knobRow = r.removeFromBottom (110);
    const int kw = knobRow.getWidth() / jmax (1, knobs.size());
    for (auto* k : knobs) k->setBounds (knobRow.removeFromLeft (kw).reduced (4));
    r.removeFromBottom (12);
    auto top = r;
    loadButton.setBounds (top.removeFromRight (140).removeFromTop (36));
    top.removeFromRight (12);
    dropArea = top;
}
}
