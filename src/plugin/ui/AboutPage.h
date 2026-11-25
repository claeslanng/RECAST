#pragma once
#include "LookAndFeel.h"

#ifndef SPECTRA_VERSION
 #define SPECTRA_VERSION "dev"
#endif
#ifndef SPECTRA_VENDOR
 #define SPECTRA_VENDOR "Claes Lanng Plugins"
#endif

namespace spectra::ui
{
/** Overlay shown when the SPECTRA logo is clicked. Click anywhere (or press Esc) to close. */
class AboutPage : public juce::Component
{
public:
    AboutPage()
    {
        setWantsKeyboardFocus (true);
        setVisible (false);
    }

    void show()
    {
        setVisible (true);
        toFront (true);
        grabKeyboardFocus();
    }

    void mouseUp (const juce::MouseEvent&) override { setVisible (false); }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey || k == juce::KeyPress::returnKey) { setVisible (false); return true; }
        return false;
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        g.fillAll (Colours::black.withAlpha (0.72f));
        auto card = getLocalBounds().withSizeKeepingCentre (620, 470);
        LookAndFeel::drawPanel (g, card.toFloat());
        g.setColour (colours::teal.withAlpha (0.5f));
        g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 14.0f, 1.2f);

        auto r = card.reduced (40, 32);
        Font title { FontOptions (46.0f, Font::bold) };
        title.setExtraKerningFactor (0.16f);
        g.setFont (title);
        g.setColour (colours::teal);
        g.drawText ("SPECTRA", r.removeFromTop (56), Justification::centredLeft);

        g.setColour (colours::text);
        g.setFont (FontOptions (17.0f));
        g.drawText ("Version " SPECTRA_VERSION "   -   by " SPECTRA_VENDOR, r.removeFromTop (26), Justification::centredLeft);
        g.setColour (colours::textDim);
        g.setFont (FontOptions (14.0f));
        g.drawText (String ("Built ") + __DATE__ + "   -   VST3 / Standalone   -   Windows 64-bit", r.removeFromTop (22), Justification::centredLeft);
        r.removeFromTop (18);

        AttributedString about;
        about.append ("Additive resynthesis instrument. ", FontOptions (15.0f, Font::bold), colours::text);
        about.append ("Drop in a sample and SPECTRA splits it into up to 512 sine partials per channel, a shaped noise layer "
                      "and a short attack transient, then plays it back with oscillators, so you can play it polyphonically, "
                      "stretch it without changing pitch, freeze it, loop it, shift its formants and morph it into a second sound.",
                      FontOptions (15.0f), colours::textDim);
        about.setWordWrap (AttributedString::byWord);
        about.draw (g, r.removeFromTop (100).toFloat());
        r.removeFromTop (8);

        LookAndFeel::drawSectionTitle (g, "QUICK TIPS", r.removeFromTop (22), Justification::centredLeft, 12.0f);
        const char* tips[] = {
            "Drop files on A (the sound) and B (the morph target). Right-click a slot to clear it.",
            "Click or drag on the partial map to set where notes start; right-click it for loop points.",
            "Double-click any knob to reset it. Hover anything for a short explanation.",
            "Projects store the analysis: moving or deleting the original samples is fine.",
            "Lower Quality (Eco / Normal) if you play many voices at once.",
        };
        g.setFont (FontOptions (14.0f));
        for (auto* t : tips)
        {
            auto line = r.removeFromTop (22);
            g.setColour (colours::teal);
            g.fillEllipse (line.getX() + 2.0f, line.getCentreY() - 2.5f, 5.0f, 5.0f);
            g.setColour (colours::text);
            g.drawText (t, line.withTrimmedLeft (16), Justification::centredLeft, true);
        }

        g.setColour (colours::textDim.withAlpha (0.7f));
        g.setFont (FontOptions (12.5f));
        g.drawText ("Made with JUCE.   Click anywhere to close.", card.reduced (40, 18).removeFromBottom (18), Justification::centredLeft);
    }
};

/** Invisible clickable area (used over the logo). */
class Hotspot : public juce::Component, public juce::SettableTooltipClient
{
public:
    Hotspot() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    std::function<void()> onClick;
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.getPosition()) && onClick) onClick();
    }
};
}
