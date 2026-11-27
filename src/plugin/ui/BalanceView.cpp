#include "BalanceView.h"
#include "LookAndFeel.h"

namespace recast::ui
{
using namespace juce;

BalanceView::BalanceView (RecastProcessor& p) : proc (p) {}

/** Fills harm[] / noise[] with powers per bar at one time (or averaged over the sound if t < 0). */
void BalanceView::compute (const Model& m, double t)
{
    std::fill (std::begin (harm), std::end (harm), 0.0f);
    std::fill (std::begin (noise), std::end (noise), 0.0f);
    const double top = jmin (16000.0, m.sampleRate * 0.5);
    // Bar k covers [lo, hi): harmonics k+1 (pitched) or log bands from 50 Hz (unpitched).
    auto barRange = [&] (int k, double& lo, double& hi)
    {
        if (m.pitched) { lo = (k + 0.5) * m.f0; hi = (k + 1.5) * m.f0; }
        else
        {
            const double l0 = std::log (50.0), l1 = std::log (top);
            lo = std::exp (l0 + (l1 - l0) * k / numBars);
            hi = std::exp (l0 + (l1 - l0) * (k + 1) / numBars);
        }
    };
    auto barOf = [&] (double hz) -> int
    {
        if (m.pitched) { const int k = (int) std::floor (hz / m.f0 - 0.5); return k >= 0 && k < numBars ? k : -1; }
        const double l0 = std::log (50.0), l1 = std::log (top);
        const int k = (int) std::floor ((std::log (jmax (hz, 1.0)) - l0) / (l1 - l0) * numBars);
        return k >= 0 && k < numBars ? k : -1;
    };

    for (int c = 0; c < m.numChannels; ++c)
    {
        const auto& cm = m.ch[c];
        if (cm.numFrames < 2) continue;
        const int f0 = t >= 0.0 ? jlimit (0, cm.numFrames - 1, (int) std::lround (m.timeToFrame (t))) : 0;
        const int f1 = t >= 0.0 ? f0 + 1 : cm.numFrames;
        const int fStep = t >= 0.0 ? 1 : jmax (1, cm.numFrames / 64);
        int frames = 0;
        for (int f = f0; f < f1; f += fStep, ++frames)
            for (int s = 0; s < cm.numSlots; ++s)
            {
                const float a = cm.a (f, s);
                if (a <= 0.0f) continue;
                const int k = barOf (cm.r (f, s) * m.f0);
                if (k >= 0) harm[k] += 0.5f * a * a;
            }
        // Noise: power in the bar's frequency range = q * width / (sr / 2).
        const int nf0 = t >= 0.0 ? jlimit (0, jmax (0, cm.numNoiseFrames - 1), (int) std::lround (m.timeToNoiseFrame (t))) : 0;
        const int nf1 = t >= 0.0 ? nf0 + 1 : cm.numNoiseFrames;
        const int nStep = t >= 0.0 ? 1 : jmax (1, cm.numNoiseFrames / 64);
        int nFrames = 0;
        for (int nf = nf0; nf < nf1; nf += nStep, ++nFrames)
            for (int k = 0; k < numBars; ++k)
            {
                double lo, hi;
                barRange (k, lo, hi);
                const double mid = 0.5 * (lo + hi);
                int b = 0;
                while (b + 1 < m.numBands && m.bandCentreHz[(size_t) b + 1] < mid) ++b;
                const float q = cm.noise[(size_t) nf * m.numBands + b];
                noise[k] += (float) (q * q * (hi - lo) / (m.sampleRate * 0.5));
            }
        for (int k = 0; k < numBars; ++k)
        {
            if (frames > 1) harm[k] /= (float) frames;
            if (nFrames > 1) noise[k] /= (float) nFrames;
        }
    }
}

void BalanceView::refresh()
{
    auto pt = proc.getPatch (focus);
    if (pt == nullptr)
    {
        for (int k = 0; k < numBars; ++k) shownH[k] = shownN[k] = 0.0f;
        repaint();
        return;
    }
    const Model& m = *pt->model;
    // Newest sounding voice, if any.
    double t = -1.0;
    for (auto& vt : proc.voiceTimes) t = jmax (t, (double) vt.load (std::memory_order_relaxed));
    if (t >= 0.0 && focus == 1)
        if (auto ptA = proc.getPatch (0))   // voice time is in sample A: map it onto B's length
            t = t / std::max (1e-6, ptA->model->lengthSeconds()) * m.lengthSeconds();
    if (t >= 0.0) compute (m, t);
    else
    {
        if (avgGen != proc.getPatchGeneration (focus) * 2 + (uint64_t) focus)
        {
            compute (m, -1.0);
            std::copy (std::begin (harm), std::end (harm), std::begin (avgH));
            std::copy (std::begin (noise), std::end (noise), std::begin (avgN));
            avgGen = proc.getPatchGeneration (focus) * 2 + (uint64_t) focus;
        }
        std::copy (std::begin (avgH), std::end (avgH), std::begin (harm));
        std::copy (std::begin (avgN), std::end (avgN), std::begin (noise));
    }
    float maxP = 1e-20f;
    for (int k = 0; k < numBars; ++k) maxP = jmax (maxP, harm[k] + noise[k]);
    for (int k = 0; k < numBars; ++k)
    {
        // Bar height = total level over an 80 dB range; split by each layer's level above the floor.
        const float total = harm[k] + noise[k];
        const float h = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (total / maxP, -120.0f) + 80.0f) / 80.0f);
        const float a = jmax (0.0f, Decibels::gainToDecibels (harm[k] / maxP, -120.0f) + 80.0f);
        const float b = jmax (0.0f, Decibels::gainToDecibels (noise[k] / maxP, -120.0f) + 80.0f);
        const float nFrac = a + b > 0.0f ? b / (a + b) : 0.0f;
        const float targetN = h * nFrac, targetH = h - targetN;
        shownH[k] += 0.4f * (targetH - shownH[k]);
        shownN[k] += 0.4f * (targetN - shownN[k]);
    }
    repaint();
}

void BalanceView::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const float gap = jmax (1.5f, r.getWidth() / numBars * 0.22f);
    const float bw = r.getWidth() / numBars - gap;
    for (int k = 0; k < numBars; ++k)
    {
        const float x = r.getX() + k * (bw + gap);
        const float hh = shownH[k] * r.getHeight(), nh = shownN[k] * r.getHeight();
        g.setColour (colours::teal);
        g.fillRect (x, r.getBottom() - hh, bw, hh);
        g.setColour (colours::pink);
        g.fillRect (x, r.getBottom() - hh - nh, bw, nh);
    }
}
}
