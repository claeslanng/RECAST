#pragma once
#include "../PluginProcessor.h"

namespace spectra::ui
{
/** Time x frequency view of sample A: partials as lines (brightness = amplitude) over a pink
    haze for the noise layer, with per-voice playheads, the position / freeze marker and the
    loop region. Click or drag to set the start position; right-click for loop points. */
class PartialMap : public juce::Component, public juce::SettableTooltipClient,
                   public juce::FileDragAndDropTarget
{
public:
    explicit PartialMap (SpectraProcessor&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    /** Called by the editor timer (30 Hz). */
    void refresh();

private:
    void rebuildImage (const Patch&);
    float xForTime (double frac) const;
    double fracForX (float x) const;
    float yForHz (double hz) const;
    void setParam (const char* id, float value01);

    SpectraProcessor& proc;
    juce::Image image;
    uint64_t imageGen = (uint64_t) -1;
    double minHz = 40.0, maxHz = 16000.0;
    bool dragging = false;
    juce::RangedAudioParameter* posParam = nullptr;
};
}
