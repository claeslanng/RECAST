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
    setResizable (true, true);
    setResizeLimits (600, 360, 2400, 1400);
    setSize (900, 420);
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
                                  proc.loadSample (fc.getResult());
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
        if (isAudioFile (f)) { proc.loadSample (File (f)); break; }
    repaint();
}

void SpectraEditor::timerCallback()
{
    String name, note, err = proc.getLastError();
    if (auto pt = proc.getPatch())
    {
        name = pt->name;
        if (pt->pitch.pitched)
            note = MidiMessage::getMidiNoteName (roundToInt (pt->rootMidi()), true, true, 5)
                 + "  (" + String (pt->pitch.f0, 1) + " Hz)";
        else
            note = "no clear pitch - using C4 (130.8 Hz)";
    }
    const bool loading = proc.isLoading();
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
    g.drawText ("ADDITIVE RESYNTHESIS  -  milestone 1 (sampler)", header, Justification::centredLeft);

    g.setColour (panel);
    g.fillRoundedRectangle (dropArea.toFloat(), 8.0f);
    g.setColour (dragOver ? teal : Colour (0xff2a2f36));
    g.drawRoundedRectangle (dropArea.toFloat().reduced (1.0f), 8.0f, dragOver ? 2.0f : 1.0f);

    auto text = dropArea.reduced (20);
    g.setFont (FontOptions (20.0f, Font::bold));
    g.setColour (Colours::white);
    if (shownLoading)
        g.drawText ("Loading...", text.removeFromTop (30), Justification::centredLeft);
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
    auto top = r;
    loadButton.setBounds (top.removeFromRight (140).removeFromTop (36));
    top.removeFromRight (12);
    dropArea = top;
}
}
