#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_data_structures/juce_data_structures.h>

namespace recast::ui
{
/** Current skin colours. They change when a skin is applied (all RECAST windows follow).
    "teal" is the accent colour and "pink" the noise colour of the active skin. */
namespace colours
{
    inline juce::Colour bg        { 0xff0d0f12 };
    inline juce::Colour frame     { 0xff15181c };
    inline juce::Colour panel     { 0xff1a1d22 };
    inline juce::Colour panelEdge { 0xff2a2f36 };
    inline juce::Colour mapBg     { 0xff0a0b0d };
    inline juce::Colour teal      { 0xff5ee0c8 };
    inline juce::Colour pink      { 0xffff6fa8 };
    inline juce::Colour text      { 0xffe8ecf1 };
    inline juce::Colour textDim   { 0xff8a919b };
    inline juce::Colour knobTrack { 0xff2c3138 };
    inline juce::Colour knobCap   { 0xff22262c };
    inline juce::Colour knobEdge  { 0xff333a43 };
    inline juce::Colour onAccent  { 0xff0d0f12 };   // text drawn on the accent colour
    inline juce::Colour whiteKey  { 0xffe9ecef };
    inline juce::Colour blackKey  { 0xff15181c };
    inline juce::Colour keyLine   { 0xffc4c9cf };
}

/** Skins: Midnight (default), Ember, Arctic. The choice is stored in the user's settings. */
struct Skins
{
    static juce::StringArray names();
    static int current();
    static void apply (int index, bool save = true);   // sets colours:: and remembers the choice
    static void loadSaved();                           // applies the remembered skin
};

/** RECAST theme: arc knobs with a capped dial, pill toggles, flat buttons, drawn icons. */
class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    void refreshColours();   // after a skin change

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
