#include "LookAndFeel.h"

namespace spectra::ui
{
using namespace juce;

LookAndFeel::LookAndFeel()
{
    setColour (ResizableWindow::backgroundColourId, colours::bg);
    setColour (PopupMenu::backgroundColourId, colours::panel);
    setColour (PopupMenu::textColourId, colours::text);
    setColour (PopupMenu::highlightedBackgroundColourId, colours::teal.withAlpha (0.25f));
    setColour (PopupMenu::highlightedTextColourId, colours::text);
    setColour (TextButton::textColourOffId, colours::text);
    setColour (TextButton::textColourOnId, colours::bg);
    setColour (Slider::rotarySliderFillColourId, colours::teal);
    setColour (TooltipWindow::backgroundColourId, colours::panel);
    setColour (TooltipWindow::textColourId, colours::text);
    setColour (TooltipWindow::outlineColourId, colours::panelEdge);
    setColour (AlertWindow::backgroundColourId, colours::panel);
    setColour (AlertWindow::textColourId, colours::text);
}

void LookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                                    float startAngle, float endAngle, Slider& slider)
{
    const auto bounds = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.0f);
    const float radius = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float track = jmax (2.5f, radius * 0.13f);
    const float arcR = radius - track * 0.5f;
    const float angle = startAngle + pos * (endAngle - startAngle);

    Path bgArc;
    bgArc.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::knobTrack);
    g.strokePath (bgArc, PathStrokeType (track, PathStrokeType::curved, PathStrokeType::rounded));

    // Bipolar parameters (centre default) draw from the middle.
    const double mid = 0.5 * (slider.getMinimum() + slider.getMaximum());
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0 && std::abs (mid) < 1e-6;
    const float from = bipolar ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle) : startAngle;
    if (std::abs (angle - from) > 0.001f)
    {
        Path valueArc;
        valueArc.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, jmin (from, angle), jmax (from, angle), true);
        g.setColour (slider.isEnabled() ? colours::teal : colours::textDim);
        g.strokePath (valueArc, PathStrokeType (track, PathStrokeType::curved, PathStrokeType::rounded));
    }

    const float innerR = arcR - track * 1.4f;
    g.setColour (Colour (0xff1e2227));
    g.fillEllipse (Rectangle<float> (innerR * 2, innerR * 2).withCentre (c));
    g.setColour (Colour (0xff2e343c));
    g.drawEllipse (Rectangle<float> (innerR * 2, innerR * 2).withCentre (c), 1.0f);

    const Point<float> p1 = c.getPointOnCircumference (innerR * 0.25f, angle);
    const Point<float> p2 = c.getPointOnCircumference (innerR * 0.85f, angle);
    g.setColour (colours::text);
    g.drawLine ({ p1, p2 }, jmax (1.8f, radius * 0.07f));
}

void LookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const float corner = jmin (8.0f, r.getHeight() * 0.3f);
    const bool on = b.getToggleState();
    if (on)
    {
        g.setColour (colours::teal.brighter (down ? 0.2f : (over ? 0.08f : 0.0f)));
        g.fillRoundedRectangle (r, corner);
    }
    else
    {
        g.setColour (colours::panel.brighter (down ? 0.15f : (over ? 0.07f : 0.0f)));
        g.fillRoundedRectangle (r, corner);
        g.setColour (colours::panelEdge.brighter (over ? 0.2f : 0.0f));
        g.drawRoundedRectangle (r, corner, 1.2f);
    }
}

Font LookAndFeel::getTextButtonFont (TextButton&, int h)
{
    return FontOptions (jlimit (11.0f, 18.0f, h * 0.45f));
}

Font LookAndFeel::getPopupMenuFont()
{
    return FontOptions (15.0f);
}

void LookAndFeel::drawButtonText (Graphics& g, TextButton& b, bool over, bool)
{
    const int arrow = (int) b.getProperties().getWithDefault ("arrow", 0);
    if (arrow != 0)
    {
        // Previous / next triangle.
        const auto c = b.getLocalBounds().toFloat().getCentre();
        const float sz = jmin (b.getWidth(), b.getHeight()) * 0.22f;
        Path p;
        if (arrow < 0) p.addTriangle (c.x + sz * 0.6f, c.y - sz, c.x + sz * 0.6f, c.y + sz, c.x - sz * 0.8f, c.y);
        else           p.addTriangle (c.x - sz * 0.6f, c.y - sz, c.x - sz * 0.6f, c.y + sz, c.x + sz * 0.8f, c.y);
        g.setColour (over ? colours::teal : colours::text);
        g.fillPath (p);
        return;
    }
    Font f = getTextButtonFont (b, b.getHeight());
    if (b.getProperties()["caps"]) f.setExtraKerningFactor (0.12f);
    g.setFont (f);
    g.setColour (b.getToggleState() ? colours::bg : (b.isEnabled() ? colours::text : colours::textDim));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (8, 2), Justification::centred, 1);
}

void LookAndFeel::drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool down)
{
    // Pill switch + label.
    auto r = b.getLocalBounds().toFloat();
    const float h = jmin (18.0f, r.getHeight() - 4.0f);
    auto pill = r.removeFromLeft (h * 1.9f).withSizeKeepingCentre (h * 1.9f, h);
    const bool on = b.getToggleState();
    g.setColour (on ? colours::teal : colours::knobTrack.brighter (over ? 0.15f : 0.0f));
    g.fillRoundedRectangle (pill, h * 0.5f);
    const float knob = h - 4.0f;
    const float kx = on ? pill.getRight() - knob - 2.0f : pill.getX() + 2.0f;
    g.setColour (on ? colours::bg : colours::text.withAlpha (down ? 1.0f : 0.85f));
    g.fillEllipse (kx, pill.getY() + 2.0f, knob, knob);
    r.removeFromLeft (8.0f);
    g.setColour (b.isEnabled() ? colours::text : colours::textDim);
    g.setFont (FontOptions (jlimit (11.0f, 15.0f, r.getHeight() * 0.5f)));
    g.drawFittedText (b.getButtonText(), r.toNearestInt(), Justification::centredLeft, 1);
}

void LookAndFeel::drawSectionTitle (Graphics& g, const String& text, Rectangle<int> r, Justification j, float size)
{
    Font f { FontOptions (size) };
    f.setExtraKerningFactor (0.18f);
    g.setFont (f);
    g.setColour (colours::textDim);
    g.drawText (text, r, j, false);
}

void LookAndFeel::drawPanel (Graphics& g, Rectangle<float> r)
{
    g.setColour (colours::frame);
    g.fillRoundedRectangle (r, 14.0f);
    g.setColour (colours::panelEdge.withAlpha (0.7f));
    g.drawRoundedRectangle (r.reduced (0.5f), 14.0f, 1.0f);
}
}
