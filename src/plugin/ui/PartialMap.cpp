#include "PartialMap.h"
#include "LookAndFeel.h"
#include "SampleSlot.h"

namespace recast::ui
{
using namespace juce;

PartialMap::PartialMap (RecastProcessor& p) : proc (p)
{
    posParam = proc.state.getParameter (param::posStart);
    setMouseCursor (MouseCursor::IBeamCursor);
}

float PartialMap::xForTime (double frac) const   { return (float) (jlimit (0.0, 1.0, frac) * getWidth()); }
double PartialMap::fracForX (float x) const      { return jlimit (0.0, 1.0, (double) x / jmax (1, getWidth())); }

float PartialMap::yForHz (double hz) const
{
    const double t = (std::log (jmax (hz, 1.0)) - std::log (minHz)) / (std::log (maxHz) - std::log (minHz));
    return (float) ((1.0 - t) * getHeight());
}

void PartialMap::rebuildImage (const Patch& pt)
{
    const Model& m = *pt.model;
    const int W = 1400, H = 640;
    maxHz = jmin (16000.0, m.sampleRate * 0.5);
    const double lmin = std::log (minHz), lspan = std::log (maxHz) - lmin;
    auto rowForHz = [&] (double hz) { return (1.0 - (std::log (jmax (hz, 1.0)) - lmin) / lspan) * (H - 1); };

    // ---- noise haze (pink), from the noise envelope of channel 0
    std::vector<float> haze ((size_t) W * H, 0.0f);
    {
        const auto& cm = m.ch[0];
        float maxN = 1e-12f;
        for (float v : cm.noise) maxN = jmax (maxN, v);
        const int B = m.numBands;
        std::vector<float> rowBand ((size_t) H);
        for (int y = 0; y < H; ++y)
        {
            const double hz = std::exp (lmin + (1.0 - (double) y / (H - 1)) * lspan);
            int b = 0;
            while (b + 1 < B && m.bandCentreHz[(size_t) b + 1] < hz) ++b;
            rowBand[(size_t) y] = (float) b;
        }
        for (int x = 0; x < W && cm.numNoiseFrames > 0; ++x)
        {
            const double t = (double) x / (W - 1) * m.lengthSeconds();
            const int nf = jlimit (0, cm.numNoiseFrames - 1, (int) std::lround (m.timeToNoiseFrame (t)));
            for (int y = 0; y < H; ++y)
            {
                const float v = cm.noise[(size_t) nf * B + (size_t) rowBand[(size_t) y]];
                const float db = Decibels::gainToDecibels (v / maxN, -100.0f);
                haze[(size_t) y * W + x] = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            }
        }
    }

    // ---- partials: brightness buffer (max of both channels)
    std::vector<float> bright ((size_t) W * H, 0.0f);
    float maxDb = -200.0f;
    for (int c = 0; c < m.numChannels; ++c)
        for (float a : m.ch[c].amp) if (a > 0.0f) maxDb = jmax (maxDb, Decibels::gainToDecibels (a));
    auto plot = [&] (int x, float y, float b)
    {
        const int yi = (int) y;
        const float fr = y - (float) yi;
        if (yi >= 0 && yi < H)         { auto& p = bright[(size_t) yi * W + x]; p = jmax (p, b * (1.0f - fr)); }
        if (yi + 1 >= 0 && yi + 1 < H) { auto& p = bright[(size_t) (yi + 1) * W + x]; p = jmax (p, b * fr); }
        if (yi - 1 >= 0 && yi - 1 < H) { auto& p = bright[(size_t) (yi - 1) * W + x]; p = jmax (p, b * 0.35f * (1.0f - fr)); }
        if (yi + 2 >= 0 && yi + 2 < H) { auto& p = bright[(size_t) (yi + 2) * W + x]; p = jmax (p, b * 0.35f * fr); }
    };
    for (int c = 0; c < m.numChannels; ++c)
    {
        const auto& cm = m.ch[c];
        if (cm.numFrames < 2) continue;
        for (int s = 0; s < cm.numSlots; ++s)
        {
            float prevY = -1.0f;
            for (int x = 0; x < W; ++x)
            {
                const double t = (double) x / (W - 1) * m.lengthSeconds();
                const double pos = jlimit (0.0, (double) cm.numFrames - 1.001, m.timeToFrame (t));
                const int f = (int) pos;
                const float fr = (float) (pos - f);
                const float a0 = cm.a (f, s), a1 = cm.a (f + 1, s);
                if (a0 <= 0.0f && a1 <= 0.0f) { prevY = -1.0f; continue; }
                const float a = a0 + fr * (a1 - a0);
                const float r = cm.r (f, s);
                if (a <= 0.0f || r <= 0.0f) { prevY = -1.0f; continue; }
                const float db = Decibels::gainToDecibels (a);
                const float b = jlimit (0.0f, 1.0f, (db - (maxDb - 56.0f)) / 56.0f);
                if (b <= 0.0f) { prevY = -1.0f; continue; }
                const float y = (float) rowForHz (r * m.f0);
                if (prevY >= 0.0f && std::abs (y - prevY) > 1.0f && std::abs (y - prevY) < 40.0f)
                    for (float yy = jmin (y, prevY); yy < jmax (y, prevY); yy += 1.0f) plot (x, yy, b);
                plot (x, y, b);
                prevY = y;
            }
        }
    }

    // ---- compose
    image = Image (Image::RGB, W, H, false);
    Image::BitmapData bd (image, Image::BitmapData::writeOnly);
    const Colour base = colours::mapBg;
    const Colour dimTeal (0xff1d5a50);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            const float h = haze[(size_t) y * W + x];
            Colour col = base.interpolatedWith (colours::pink, h * h * 0.2f);
            const float b = bright[(size_t) y * W + x];
            if (b > 0.0f)
            {
                const float k = std::pow (b, 0.9f);
                const Colour line = k < 0.5f ? dimTeal.interpolatedWith (colours::teal, k * 2.0f)
                                             : colours::teal.interpolatedWith (Colours::white, (k - 0.5f) * 2.0f);
                col = col.interpolatedWith (line, jlimit (0.0f, 1.0f, 0.35f + k) * jmin (1.0f, b * 4.0f));
            }
            bd.setPixelColour (x, y, col);
        }
}

void PartialMap::refresh()
{
    const uint64_t gen = proc.getPatchGeneration (focus);
    if (gen != imageGen)
    {
        imageGen = gen;
        if (auto pt = proc.getPatch (focus)) rebuildImage (*pt);
        else image = {};
    }
    repaint();
}

void PartialMap::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::mapBg);
    g.fillRect (r);
    auto pt = proc.getPatch (focus);
    if (! image.isValid() || pt == nullptr)
    {
        g.setColour (colours::textDim);
        g.setFont (FontOptions (17.0f));
        g.drawFittedText (proc.isLoading (0) ? "Analysing..." : "Drop a sample here (WAV, AIFF or FLAC)\nor click the A button above",
                          getLocalBounds().reduced (20), Justification::centred, 3);
        return;
    }
    g.drawImage (image, r, RectanglePlacement::stretchToFit);

    // Frequency grid labels
    g.setFont (FontOptions (11.0f));
    for (double hz : { 100.0, 1000.0, 10000.0 })
    {
        if (hz > maxHz) continue;
        const float y = yForHz (hz);
        g.setColour (Colours::white.withAlpha (0.06f));
        g.drawHorizontalLine ((int) y, 0.0f, r.getWidth());
        g.setColour (colours::textDim.withAlpha (0.8f));
        g.drawText (hz >= 1000.0 ? String ((int) (hz / 1000)) + "k" : String ((int) hz), 4, (int) y - 13, 40, 12, Justification::left);
    }

    auto& st = proc.state;
    // Voices report time in sample A; positions are shown as a fraction of the length either way.
    auto ptA = proc.getPatch (0);
    const double len = ptA != nullptr ? ptA->model->lengthSeconds() : pt->model->lengthSeconds();
    const bool loopOn = st.getRawParameterValue (param::loop)->load() > 0.5f;
    const bool freeze = st.getRawParameterValue (param::freeze)->load() > 0.5f;
    const float pos = st.getRawParameterValue (param::posStart)->load();

    if (loopOn)
    {
        float rawS = st.getRawParameterValue (param::loopStart)->load(), rawE = st.getRawParameterValue (param::loopEnd)->load();
        if (rawE < rawS) std::swap (rawS, rawE);
        float ls = proc.effLoopStart.load(), le = proc.effLoopEnd.load();   // after Loop Snap
        if (std::abs (ls - rawS) > 0.002f || std::abs (le - rawE) > 0.002f)
        {
            g.setColour (colours::teal.withAlpha (0.35f));
            const float dash[] = { 3.0f, 4.0f };
            for (float fr : { rawS, rawE })
                g.drawDashedLine (Line<float> (xForTime (fr), 0.0f, xForTime (fr), r.getHeight()), dash, 2, 1.0f);
        }
        if (le < ls) std::swap (ls, le);
        const float fade = st.getRawParameterValue (param::loopFade)->load();
        const float x0 = xForTime (ls), x1 = xForTime (le);
        const float fadeW = jmin ((float) ((le - ls) * fade), ls) * (float) getWidth();
        g.setColour (Colours::white.withAlpha (0.06f));
        g.fillRect (x0, 0.0f, x1 - x0, r.getHeight());
        g.setGradientFill (ColourGradient (colours::teal.withAlpha (0.0f), x1 - fadeW, 0.0f, colours::teal.withAlpha (0.16f), x1, 0.0f, false));
        g.fillRect (x1 - fadeW, 0.0f, fadeW, r.getHeight());
        g.setColour (colours::teal.withAlpha (0.8f));
        g.drawVerticalLine ((int) x0, 0.0f, r.getHeight());
        g.drawVerticalLine ((int) x1, 0.0f, r.getHeight());
        g.setFont (FontOptions (12.0f, Font::bold));
        g.drawText ("LOOP", (int) x0 + 6, (int) r.getBottom() - 20, 60, 16, Justification::left);
    }

    // Start position / freeze marker
    const float px = xForTime (pos);
    if (freeze)
    {
        g.setColour (Colours::white.withAlpha (0.08f));
        g.fillRect (px - 18.0f, 0.0f, 36.0f, r.getHeight());
        g.setColour (Colours::white);
        g.fillRect (px - 1.0f, 0.0f, 2.0f, r.getHeight());
        g.setFont (FontOptions (13.0f, Font::bold));
        g.drawText ("FREEZE", (int) px + 8, 8, 80, 16, Justification::left);
    }
    else
    {
        Path tri;
        tri.addTriangle (px - 6.0f, 0.0f, px + 6.0f, 0.0f, px, 9.0f);
        g.setColour (Colours::white.withAlpha (0.85f));
        g.fillPath (tri);
        g.setColour (Colours::white.withAlpha (0.25f));
        g.drawVerticalLine ((int) px, 0.0f, r.getHeight());
    }

    // Playheads, one per sounding voice
    g.setColour (colours::teal);
    for (auto& vt : proc.voiceTimes)
    {
        const float t = vt.load (std::memory_order_relaxed);
        if (t < 0.0f || freeze) continue;
        const float x = xForTime (t / len);
        g.fillRect (x - 0.75f, 0.0f, 1.5f, r.getHeight());
    }
}

void PartialMap::setParam (const char* id, float value)
{
    if (auto* p = proc.state.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

void PartialMap::mouseDown (const MouseEvent& e)
{
    if (proc.getPatch (focus) == nullptr) return;
    if (e.mods.isPopupMenu())
    {
        const float frac = (float) fracForX ((float) e.x);
        PopupMenu m;
        m.addItem (1, "Set start position here");
        m.addItem (2, "Set loop start here");
        m.addItem (3, "Set loop end here");
        const bool loopOn = proc.state.getRawParameterValue (param::loop)->load() > 0.5f;
        m.addItem (4, "Loop", true, loopOn);
        m.addItem (5, "Find the best loop automatically");
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [this, frac, loopOn] (int r)
        {
            if (r == 1) setParam (param::posStart, frac);
            if (r == 2) setParam (param::loopStart, frac);
            if (r == 3) setParam (param::loopEnd, frac);
            if (r == 4) setParam (param::loop, loopOn ? 0.0f : 1.0f);
            if (r == 5) proc.findLoop();
        });
        return;
    }
    dragging = true;
    posParam->beginChangeGesture();
    posParam->setValueNotifyingHost ((float) fracForX ((float) e.x));
}

void PartialMap::mouseDrag (const MouseEvent& e)
{
    if (dragging) posParam->setValueNotifyingHost ((float) fracForX ((float) e.x));
}

void PartialMap::mouseUp (const MouseEvent&)
{
    if (dragging) { posParam->endChangeGesture(); dragging = false; }
}

bool PartialMap::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files) if (SampleSlot::isAudioFile (f)) return true;
    return false;
}

void PartialMap::filesDropped (const StringArray& files, int, int)
{
    for (auto& f : files)
        if (SampleSlot::isAudioFile (f)) { proc.loadSample (focus, File (f)); break; }
}
}
