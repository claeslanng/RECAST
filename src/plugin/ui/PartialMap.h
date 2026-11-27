#pragma once
#include "../PluginProcessor.h"

namespace recast::ui
{
/** Time x frequency view of sample A: partials as lines (brightness = amplitude) over a pink
    haze for the noise layer, with per-voice playheads, the position / freeze marker and the
    loop region. Click or drag to set the start position; right-click for loop points. */
class PartialMap : public juce::Component, public juce::SettableTooltipClient,
                   public juce::FileDragAndDropTarget
{
public:
    explicit PartialMap (RecastProcessor&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    /** Called by the editor timer (30 Hz). */
    void refresh();
    /** Which sample the map shows: 0 = A, 1 = B. */
    void setFocus (int slot) { focus = slot; imageGen = (uint64_t) -1; refresh(); }
    int getFocus() const { return focus; }
    /** Redraw the cached image (after a skin change). */
    void invalidate() { imageGen = (uint64_t) -1; }

private:
    void rebuildImage (const Patch&);
    float xForTime (double frac) const;
    double fracForX (float x) const;
    float yForHz (double hz) const;
    void setParam (const char* id, float value01);

    RecastProcessor& proc;
    juce::Image image;
    uint64_t imageGen = (uint64_t) -1;
    int focus = 0;
    double minHz = 40.0, maxHz = 16000.0;
    bool dragging = false;
    juce::RangedAudioParameter* posParam = nullptr;
};
}
