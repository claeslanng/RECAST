#pragma once
#include "PluginProcessor.h"
#include "ui/Knob.h"

namespace spectra
{
class SpectraEditor : public juce::AudioProcessorEditor,
                      public juce::FileDragAndDropTarget,
                      private juce::Timer
{
public:
    explicit SpectraEditor (SpectraProcessor&);
    ~SpectraEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    void timerCallback() override;
    void openLoadDialog();

    SpectraProcessor& proc;
    juce::TextButton loadButton { "Load sample" };
    juce::MidiKeyboardComponent keyboard;
    juce::OwnedArray<ui::Knob> knobs;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> dropArea;
    bool dragOver = false;
    juce::String shownName, shownNote, shownError;
    bool shownLoading = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectraEditor)
};
}
