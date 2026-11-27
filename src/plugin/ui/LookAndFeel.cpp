#include "LookAndFeel.h"

namespace recast::ui
{
using namespace juce;

// =================================================================== skins
namespace
{
struct SkinDef
{
    const char* name;
    uint32 bg, frame, panel, panelEdge, mapBg, accent, noise, text, textDim,
           knobTrack, knobCap, knobEdge, onAccent, whiteKey, blackKey, keyLine;
};

const SkinDef skinDefs[] = {
    // Midnight: the original look from the concept image.
    { "Midnight", 0xff0d0f12, 0xff15181c, 0xff1a1d22, 0xff2a2f36, 0xff0a0b0d, 0xff5ee0c8, 0xffff6fa8, 0xffe8ecf1, 0xff8a919b,
                  0xff2c3138, 0xff22262c, 0xff333a43, 0xff0d0f12, 0xffe9ecef, 0xff15181c, 0xffc4c9cf },
    // Ember: warm dark brown with amber accent and violet noise.
    { "Ember",    0xff110d0b, 0xff1a1411, 0xff221a16, 0xff3a2c25, 0xff0c0807, 0xffffa24a, 0xffb98cff, 0xfff4ece6, 0xffa39187,
                  0xff3a2d27, 0xff2a201b, 0xff4a3a31, 0xff1a0f08, 0xfff2e9e2, 0xff1d1512, 0xffcfc2b8 },
    // Arctic: light panels, deep-blue map, blue accent and magenta noise.
    { "Arctic",   0xffdfe5ec, 0xffeef2f6, 0xfffafbfc, 0xffc6cfd9, 0xff0f1822, 0xff1f8fff, 0xffe0457b, 0xff18202b, 0xff5b6878,
                  0xffd3dae2, 0xfff4f6f9, 0xffb9c3cf, 0xffffffff, 0xffffffff, 0xff27303c, 0xffbfc7d1 },
};

int currentSkin = 0;

std::unique_ptr<PropertiesFile> openSettings()
{
    PropertiesFile::Options o;
    o.applicationName = "RECAST";
    o.folderName = "Claes Lanng Plugins";
    o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    return std::make_unique<PropertiesFile> (o);
}
}

StringArray Skins::names()
{
    StringArray n;
    for (auto& s : skinDefs) n.add (s.name);
    return n;
}

int Skins::current() { return currentSkin; }

void Skins::apply (int index, bool save)
{
    index = jlimit (0, (int) std::size (skinDefs) - 1, index);
    const auto& d = skinDefs[index];
    colours::bg = Colour (d.bg);           colours::frame = Colour (d.frame);
    colours::panel = Colour (d.panel);     colours::panelEdge = Colour (d.panelEdge);
    colours::mapBg = Colour (d.mapBg);     colours::teal = Colour (d.accent);
    colours::pink = Colour (d.noise);      colours::text = Colour (d.text);
    colours::textDim = Colour (d.textDim); colours::knobTrack = Colour (d.knobTrack);
    colours::knobCap = Colour (d.knobCap); colours::knobEdge = Colour (d.knobEdge);
    colours::onAccent = Colour (d.onAccent);
    colours::whiteKey = Colour (d.whiteKey); colours::blackKey = Colour (d.blackKey); colours::keyLine = Colour (d.keyLine);
    currentSkin = index;
    if (save)
    {
        auto settings = openSettings();
        settings->setValue ("skin", d.name);
        settings->saveIfNeeded();
    }
}

void Skins::loadSaved()
{
    static bool loaded = false;
    if (loaded) return;
    loaded = true;
    auto settings = openSettings();
    const int idx = names().indexOf (settings->getValue ("skin", "Midnight"));
    apply (jmax (0, idx), false);
}

// =================================================================== look and feel
LookAndFeel::LookAndFeel()
{
    Skins::loadSaved();
    refreshColours();
}

void LookAndFeel::refreshColours()
{
    setColour (ResizableWindow::backgroundColourId, colours::bg);
    setColour (PopupMenu::backgroundColourId, colours::panel);
    setColour (PopupMenu::textColourId, colours::text);
    setColour (PopupMenu::headerTextColourId, colours::textDim);
    setColour (PopupMenu::highlightedBackgroundColourId, colours::teal.withAlpha (0.25f));
    setColour (PopupMenu::highlightedTextColourId, colours::text);
    setColour (TextButton::textColourOffId, colours::text);
    setColour (TextButton::textColourOnId, colours::onAccent);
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
    const auto bounds = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
    const float radius = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float track = jmax (3.0f, radius * 0.14f);
    const float arcR = radius - track * 0.5f;
    const float angle = startAngle + pos * (endAngle - startAngle);
    const bool hot = slider.isMouseOverOrDragging() && slider.isEnabled();

    // Track
    Path bgArc;
    bgArc.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::knobTrack.brighter (hot ? 0.12f : 0.0f));
    g.strokePath (bgArc, PathStrokeType (track, PathStrokeType::curved, PathStrokeType::rounded));

    // Value arc with a soft glow. Bipolar parameters (centre default) draw from the middle.
    const double mid = 0.5 * (slider.getMinimum() + slider.getMaximum());
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0 && std::abs (mid) < 1e-6;
    const float from = bipolar ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle) : startAngle;
    const Colour accent = slider.isEnabled() ? colours::teal : colours::textDim;
    if (std::abs (angle - from) > 0.001f)
    {
        Path valueArc;
        valueArc.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, jmin (from, angle), jmax (from, angle), true);
        g.setColour (accent.withAlpha (hot ? 0.28f : 0.16f));
        g.strokePath (valueArc, PathStrokeType (track * 2.2f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (accent);
        g.strokePath (valueArc, PathStrokeType (track, PathStrokeType::curved, PathStrokeType::rounded));
    }

    // Cap: shadow, gradient body, rim
    const float capR = arcR - track * 1.35f;
    auto cap = Rectangle<float> (capR * 2, capR * 2).withCentre (c);
    g.setColour (Colours::black.withAlpha (0.28f));
    g.fillEllipse (cap.translated (0.0f, capR * 0.08f).expanded (capR * 0.04f));
    g.setGradientFill (ColourGradient (colours::knobCap.brighter (0.10f), c.x, cap.getY(),
                                       colours::knobCap.darker (0.12f), c.x, cap.getBottom(), false));
    g.fillEllipse (cap);
    g.setColour (colours::knobEdge.brighter (hot ? 0.25f : 0.0f));
    g.drawEllipse (cap.reduced (0.5f), 1.0f);

    // Pointer: line from near the centre to the rim, with a dot at its end.
    const Point<float> p1 = c.getPointOnCircumference (capR * 0.22f, angle);
    const Point<float> p2 = c.getPointOnCircumference (capR * 0.78f, angle);
    g.setColour (colours::text);
    g.drawLine ({ p1, p2 }, jmax (2.0f, radius * 0.075f));
    const float dot = jmax (2.5f, track * 0.55f);
    g.setColour (accent.brighter (0.25f));
    g.fillEllipse (Rectangle<float> (dot, dot).withCentre (c.getPointOnCircumference (arcR, angle)));
}

void LookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const float corner = jmin (8.0f, r.getHeight() * 0.3f);
    const bool on = b.getToggleState();
    const float alpha = b.isEnabled() ? 1.0f : 0.45f;
    if (on)
    {
        g.setColour (colours::teal.brighter (down ? 0.2f : (over ? 0.08f : 0.0f)).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r, corner);
    }
    else
    {
        g.setColour (colours::panel.brighter (down ? 0.15f : (over ? 0.07f : 0.0f)).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r, corner);
        g.setColour ((over ? colours::teal.withAlpha (0.6f) : colours::panelEdge).withMultipliedAlpha (alpha));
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
    const int icon = (int) b.getProperties().getWithDefault ("arrow", 0);
    const Colour iconColour = ! b.isEnabled() ? colours::textDim.withAlpha (0.5f)
                            : b.getToggleState() ? colours::onAccent
                            : (over ? colours::teal : colours::text);
    if (icon != 0)
    {
        const auto c = b.getLocalBounds().toFloat().getCentre();
        const float sz = jmin (b.getWidth(), b.getHeight()) * 0.22f;
        g.setColour (iconColour);
        if (icon == -1 || icon == 1)   // previous / next triangle
        {
            Path p;
            if (icon < 0) p.addTriangle (c.x + sz * 0.6f, c.y - sz, c.x + sz * 0.6f, c.y + sz, c.x - sz * 0.8f, c.y);
            else          p.addTriangle (c.x - sz * 0.6f, c.y - sz, c.x - sz * 0.6f, c.y + sz, c.x + sz * 0.8f, c.y);
            g.fillPath (p);
        }
        else if (icon == 2 || icon == 3)   // undo / redo: curved arrow
        {
            const float dir = icon == 2 ? 1.0f : -1.0f;
            const float r = sz * 1.15f;
            Path arc;
            arc.addCentredArc (c.x, c.y + r * 0.15f, r, r, 0.0f, -2.2f * dir, 1.3f * dir, true);
            g.strokePath (arc, PathStrokeType (jmax (1.6f, sz * 0.32f), PathStrokeType::curved, PathStrokeType::rounded));
            const auto tip = c.translated (0.0f, r * 0.15f).getPointOnCircumference (r, -2.2f * dir);
            Path head;
            head.addTriangle (tip.x - sz * 0.75f * dir, tip.y - sz * 0.05f, tip.x + sz * 0.45f * dir, tip.y - sz * 0.75f,
                              tip.x + sz * 0.35f * dir, tip.y + sz * 0.55f);
            g.fillPath (head);
        }
        else if (icon == 4)   // swap: two opposite arrows
        {
            const float w = sz * 1.4f, gap = sz * 0.55f;
            const float t = jmax (1.6f, sz * 0.3f);
            g.drawLine (c.x - w, c.y - gap, c.x + w * 0.7f, c.y - gap, t);
            g.drawLine (c.x + w, c.y + gap, c.x - w * 0.7f, c.y + gap, t);
            Path a, b2;
            a.addTriangle (c.x + w * 1.1f, c.y - gap, c.x + w * 0.45f, c.y - gap - sz * 0.6f, c.x + w * 0.45f, c.y - gap + sz * 0.6f);
            b2.addTriangle (c.x - w * 1.1f, c.y + gap, c.x - w * 0.45f, c.y + gap - sz * 0.6f, c.x - w * 0.45f, c.y + gap + sz * 0.6f);
            g.fillPath (a);
            g.fillPath (b2);
        }
        return;
    }
    Font f = getTextButtonFont (b, b.getHeight());
    if (b.getProperties()["caps"]) f.setExtraKerningFactor (0.12f);
    g.setFont (f);
    g.setColour (b.getToggleState() ? colours::onAccent : (b.isEnabled() ? colours::text : colours::textDim));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 2), Justification::centred, 1);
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
    g.setColour (on ? colours::onAccent : colours::text.withAlpha (down ? 1.0f : 0.85f));
    g.fillEllipse (kx, pill.getY() + 2.0f, knob, knob);
    r.removeFromLeft (8.0f);
    g.setColour (b.isEnabled() ? colours::text : colours::textDim);
    g.setFont (FontOptions (13.0f));
    g.drawFittedText (b.getButtonText(), r.toNearestInt(), Justification::centredLeft, 2, 0.9f);   // wraps to 2 lines if needed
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
