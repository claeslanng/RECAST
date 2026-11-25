#include "SampleSlot.h"
#include "LookAndFeel.h"

namespace spectra::ui
{
using namespace juce;

SampleSlot::SampleSlot (SpectraProcessor& p, int s) : proc (p), slot (s)
{
    setMouseCursor (MouseCursor::PointingHandCursor);
    setTooltip (slot == 0 ? "Sample A: click to load, or drop a WAV / AIFF / FLAC here. Right-click to clear."
                          : "Sample B (morph target): click to load, or drop a file here. Right-click to clear.");
}

bool SampleSlot::isAudioFile (const String& f)
{
    return f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".aif") || f.endsWithIgnoreCase (".aiff")
        || f.endsWithIgnoreCase (".flac");
}

void SampleSlot::refresh()
{
    String name;
    if (auto pt = proc.getPatch (slot)) name = pt->name;
    const bool loading = proc.isLoading (slot);
    if (name != shownName || loading != shownLoading)
    {
        shownName = name;
        shownLoading = loading;
        repaint();
    }
}

void SampleSlot::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool filled = slot == 0 && shownName.isNotEmpty();
    const bool over = isMouseOver() || dragOver;
    if (filled)
    {
        g.setColour (colours::teal.brighter (over ? 0.1f : 0.0f));
        g.fillRoundedRectangle (r, 8.0f);
    }
    else
    {
        g.setColour (colours::panel.brighter (over ? 0.08f : 0.0f));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (dragOver ? colours::teal : colours::panelEdge.brighter (0.3f));
        g.drawRoundedRectangle (r, 8.0f, dragOver ? 2.0f : 1.2f);
    }
    String label = String::fromUTF8 (slot == 0 ? "A  \xc2\xb7  " : "B  \xc2\xb7  ");
    if (shownLoading)              label << "Analysing...";
    else if (shownName.isEmpty())  label << (slot == 0 ? "Load sample" : "Load morph target");
    else                           label << shownName;
    g.setColour (filled ? colours::bg : (shownName.isEmpty() && ! shownLoading ? colours::textDim : colours::text));
    g.setFont (FontOptions (jlimit (12.0f, 17.0f, getHeight() * 0.36f), filled ? Font::bold : Font::plain));
    g.drawFittedText (label, getLocalBounds().reduced (14, 2), Justification::centred, 1);
}

void SampleSlot::openChooser()
{
    chooser = std::make_unique<FileChooser> (slot == 0 ? "Load sample A" : "Load sample B (morph target)",
                                             File(), "*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [this] (const FileChooser& fc)
                          {
                              if (fc.getResult().existsAsFile())
                                  proc.loadSample (slot, fc.getResult());
                          });
}

void SampleSlot::mouseUp (const MouseEvent& e)
{
    if (! getLocalBounds().contains (e.getPosition())) return;
    if (e.mods.isPopupMenu())
    {
        PopupMenu m;
        m.addItem (1, "Load...");
        m.addItem (2, "Clear", shownName.isNotEmpty());
        if (auto pt = proc.getPatch (slot))
            m.addItem (3, "Show original file location", File (pt->path).exists());
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [this] (int r)
        {
            if (r == 1) openChooser();
            if (r == 2) proc.clearSlot (slot);
            if (r == 3) if (auto pt = proc.getPatch (slot)) File (pt->path).revealToUser();
        });
        return;
    }
    openChooser();
}

bool SampleSlot::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files) if (isAudioFile (f)) return true;
    return false;
}

void SampleSlot::filesDropped (const StringArray& files, int, int)
{
    dragOver = false;
    for (auto& f : files)
        if (isAudioFile (f)) { proc.loadSample (slot, File (f)); break; }
    repaint();
}
}
