#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace spectra::ui
{
/** Rotary knob with its name underneath and the value below that, bound to a parameter. */
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& title)
        : name (title)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setPopupDisplayEnabled (false, false, nullptr);
        addAndMakeVisible (slider);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, paramId, slider);
        param = state.getParameter (paramId);
        slider.onValueChange = [this] { repaint(); };
        slider.setDoubleClickReturnValue (true, (double) param->convertFrom0to1 (param->getDefaultValue()));
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const int textH = juce::jmin (34, r.getHeight() / 3);
        r.removeFromBottom (textH);
        const int d = juce::jmin (r.getWidth(), r.getHeight());
        slider.setBounds (r.withSizeKeepingCentre (d, d));
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        const int textH = juce::jmin (34, r.getHeight() / 3);
        auto t = r.removeFromBottom (textH);
        const float fs = juce::jlimit (10.0f, 15.0f, textH * 0.42f);
        g.setFont (juce::FontOptions (fs));
        g.setColour (juce::Colour (0xffc9ced6));
        g.drawText (name, t.removeFromTop (textH / 2), juce::Justification::centred);
        g.setColour (juce::Colours::white);
        g.drawText (param->getCurrentValueAsText(), t, juce::Justification::centred);
    }

    juce::Slider slider;

private:
    juce::String name;
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};
}
