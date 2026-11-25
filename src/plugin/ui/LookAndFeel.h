#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace spectra::ui
{
namespace colours
{
    inline const juce::Colour bg        { 0xff0d0f12 };
    inline const juce::Colour frame     { 0xff15181c };
    inline const juce::Colour panel     { 0xff1a1d22 };
    inline const juce::Colour panelEdge { 0xff2a2f36 };
    inline const juce::Colour mapBg     { 0xff0a0b0d };
    inline const juce::Colour teal      { 0xff5ee0c8 };
    inline const juce::Colour pink      { 0xffff6fa8 };
    inline const juce::Colour text      { 0xffe8ecf1 };
    inline const juce::Colour textDim   { 0xff8a919b };
    inline const juce::Colour knobTrack { 0xff2c3138 };
}

/** Dark SPECTRA theme: arc knobs with a pointer, pill toggle buttons, flat text buttons. */
class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int h) override;
    juce::Font getPopupMenuFont() override;

    /** Section title, small caps with letter spacing ("PARTIAL MAP"). */
    static void drawSectionTitle (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                                  juce::Justification = juce::Justification::centredLeft, float size = 13.0f);
    static void drawPanel (juce::Graphics&, juce::Rectangle<float>);
};
}
