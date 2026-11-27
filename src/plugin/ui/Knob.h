#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "LookAndFeel.h"

namespace recast::ui
{
/** Rotary knob bound to a parameter: dial on top, small-caps name and the value underneath.
    The dial has a fixed maximum size so knobs line up at the same size across panels. */
class Knob : public juce::Component, public juce::SettableTooltipClient
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& title, int maxDial = 50)
        : name (title.toUpperCase()), maxDialSize (maxDial)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setPopupDisplayEnabled (false, false, nullptr);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider.setMouseDragSensitivity (220);
        addAndMakeVisible (slider);
        slider.addMouseListener (this, false);   // repaint the label on hover
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, paramId, slider);
        param = state.getParameter (paramId);
        slider.onValueChange = [this] { repaint(); };
        slider.onDragStart = slider.onDragEnd = [this] { repaint(); };
        slider.setDoubleClickReturnValue (true, (double) param->convertFrom0to1 (param->getDefaultValue()));
    }

    void setMaxDial (int px) { maxDialSize = px; resized(); }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromBottom (textHeight());
        const int d = juce::jmin (r.getWidth(), r.getHeight(), maxDialSize);
        slider.setBounds (r.withSizeKeepingCentre (d, d).withY (r.getBottom() - d));
    }

    void paint (juce::Graphics& g) override
    {
        auto t = getLocalBounds().removeFromBottom (textHeight());
        const bool hot = slider.isMouseOverOrDragging();
        juce::Font label { juce::FontOptions (10.5f) };
        label.setExtraKerningFactor (0.08f);
        g.setFont (label);
        g.setColour (hot ? colours::text : colours::textDim);
        g.drawFittedText (name, t.removeFromTop (16), juce::Justification::centredBottom, 1, 0.8f);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.setColour (hot ? colours::teal : colours::text);
        g.drawFittedText (param->getCurrentValueAsText(), t, juce::Justification::centredTop, 1, 0.8f);
    }

    void setTooltip (const juce::String& t) override
    {
        SettableTooltipClient::setTooltip (t);
        slider.setTooltip (t);
    }

    juce::Slider slider;

private:
    static int textHeight() { return 34; }
    juce::String name;
    int maxDialSize;
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};
}
