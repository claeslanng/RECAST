#pragma once
#include "../PluginProcessor.h"

namespace spectra::ui
{
/** Header button for sample slot A or B: shows the sample name, opens a file chooser on click,
    accepts dropped files, right-click to clear. */
class SampleSlot : public juce::Component,
                   public juce::FileDragAndDropTarget,
                   public juce::SettableTooltipClient
{
public:
    SampleSlot (SpectraProcessor&, int slot);

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;

    /** Called by the editor's timer; repaints when something changed. */
    void refresh();
    void openChooser();

    static bool isAudioFile (const juce::String&);

private:
    SpectraProcessor& proc;
    const int slot;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String shownName, shownNote;
    bool shownLoading = false, dragOver = false;
};
}
