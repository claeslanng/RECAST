#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace spectra::ui
{
/** Rotary knob with its name underneath and the value below that, bound to a parameter. */
class Knob : public juce::Component, public juce::SettableTooltipClient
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
        const float fs = juce::jlimit (11.0f, 16.0f, textH * 0.44f);
        g.setFont (juce::FontOptions (fs));
        g.setColour (juce::Colour (0xffc9ced6));
        g.drawFittedText (name, t.removeFromTop (textH / 2), juce::Justification::centred, 1);
        g.setColour (juce::Colours::white);
        g.drawFittedText (param->getCurrentValueAsText(), t, juce::Justification::centred, 1);
    }

    void setTooltip (const juce::String& t) override
    {
        SettableTooltipClient::setTooltip (t);
        slider.setTooltip (t);
    }

    juce::Slider slider;

private:
    juce::String name;
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};
}
