#include "LoopFinder.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace recast
{
LoopFinder::LoopFinder (const Model& model) : m (model)
{
    F = m.ch[0].numFrames;
    if (F < 8) { s0 = 0; s1 = std::max (0, F - 1); return; }

    // Per frame: band levels on a log-frequency axis (40 bands, 50 Hz .. 16 kHz) from the partials
    // plus the noise layer, the overall level and the pitch deviation of the strongest partials.
    feat.assign ((size_t) F * bands, -120.0f);
    level.assign ((size_t) F, -120.0f);
    pitchDev.assign ((size_t) F, 0.0f);
    std::vector<double> power ((size_t) bands);
    const double l0 = std::log (50.0), l1 = std::log (16000.0);
    auto bandOf = [&] (double hz)
    {
        const int b = (int) ((std::log (std::max (hz, 1.0)) - l0) / (l1 - l0) * bands);
        return std::clamp (b, 0, bands - 1);
    };
    for (int f = 0; f < F; ++f)
    {
        std::fill (power.begin(), power.end(), 1e-14);
        double devSum = 0.0, devW = 0.0;
        for (int c = 0; c < m.numChannels; ++c)
        {
            const auto& cm = m.ch[c];
            if (f >= cm.numFrames) continue;
            for (int s = 0; s < cm.numSlots; ++s)
            {
                const float a = cm.a (f, s), r = cm.r (f, s);
                if (a <= 0.0f || r <= 0.0f) continue;
                power[(size_t) bandOf (r * m.f0)] += 0.5 * a * a;
                if (m.pitched && r < 8.5f)
                {
                    const double h = std::max (1.0, std::round ((double) r));
                    devSum += 1200.0 * std::log2 (r / h) * a * a;
                    devW += (double) a * a;
                }
            }
            // Noise: band power = q * width / (sr / 2), at the matching time.
            if (cm.numNoiseFrames > 0 && m.numBands > 0)
            {
                const int nf = std::clamp ((int) std::lround (m.timeToNoiseFrame (m.frameTime (f))), 0, cm.numNoiseFrames - 1);
                for (int b = 0; b + 1 < m.numBands; ++b)
                {
                    const double q = cm.noise[(size_t) nf * m.numBands + b];
                    const double width = m.bandCentreHz[(size_t) b + 1] - m.bandCentreHz[(size_t) b];
                    power[(size_t) bandOf (m.bandCentreHz[(size_t) b])] += q * q * width / (m.sampleRate * 0.5);
                }
            }
        }
        double total = 0.0;
        for (int b = 0; b < bands; ++b)
        {
            feat[(size_t) f * bands + b] = (float) (10.0 * std::log10 (power[(size_t) b]));
            total += power[(size_t) b];
        }
        level[(size_t) f] = (float) (10.0 * std::log10 (total));
        pitchDev[(size_t) f] = devW > 0.0 ? (float) (devSum / devW) : 0.0f;
    }

    // Sustained region: after the attack peak has settled (transient + 3 frames past the onset) and
    // while the level stays within 12 dB of the loudest frame.
    const float peak = *std::max_element (level.begin(), level.end());
    int onset = 0;
    while (onset < F && level[(size_t) onset] < peak - 30.0f) ++onset;
    const int afterTransient = (int) std::ceil (m.timeToFrame ((double) m.transientLength / m.sampleRate)) + 3;
    const int settle = (int) std::ceil (0.08 * m.sampleRate / m.hop);   // keep at least 80 ms clear of the attack
    s0 = std::clamp (std::max ({ onset + settle, afterTransient }), 0, F - 1);
    s1 = s0;
    for (int f = s0; f < F; ++f)
        if (level[(size_t) f] >= peak - 12.0f) s1 = f;
    if (s1 - s0 < 8) { s0 = std::max (0, onset); s1 = std::max (s0, F - 3); }

    stability.assign ((size_t) F, 0.0f);
    for (int f = 0; f < F; ++f)
    {
        const int a = std::max (0, f - 2), b = std::min (F - 1, f + 2);
        stability[(size_t) f] = 0.5f * (distance (a, f) + distance (f, b));
    }
}

double LoopFinder::frac (int f) const
{
    return std::clamp (m.frameTime (f) / std::max (1e-9, m.lengthSeconds()), 0.0, 1.0);
}

int LoopFinder::frameOf (double fraction) const
{
    return std::clamp ((int) std::lround (m.timeToFrame (fraction * m.lengthSeconds())), 0, std::max (0, F - 1));
}

float LoopFinder::distance (int a, int b) const
{
    if (feat.empty()) return 0.0f;
    // Level-weighted mean dB difference over bands (quiet bands count less), plus the overall
    // level difference and the vibrato position difference.
    const float* fa = feat.data() + (size_t) a * bands;
    const float* fb = feat.data() + (size_t) b * bands;
    const float ref = std::max (level[(size_t) a], level[(size_t) b]);
    double sum = 0.0, wsum = 0.0;
    for (int k = 0; k < bands; ++k)
    {
        const float top = std::max (fa[k], fb[k]);
        const double w = std::clamp ((top - (ref - 60.0f)) / 60.0f, 0.0f, 1.0f);
        sum += w * std::abs (fa[k] - fb[k]);
        wsum += w;
    }
    const double spectral = wsum > 0.0 ? sum / wsum : 0.0;
    return (float) (spectral + 0.5 * std::abs (level[(size_t) a] - level[(size_t) b])
                    + 0.08 * std::abs (pitchDev[(size_t) a] - pitchDev[(size_t) b]));
}

LoopFinder::Loop LoopFinder::findBest() const
{
    Loop best { 0.3, 0.8, 0.0f };
    if (F < 8 || s1 - s0 < 4) return best;
    const double framesPerSec = m.sampleRate / m.hop;
    const int minLen = std::max (4, std::min ((int) (0.2 * framesPerSec), (s1 - s0) / 2));
    const int span = s1 - s0;
    double bestCost = std::numeric_limits<double>::max();
    for (int a = s0; a <= s1 - minLen; ++a)
        for (int b = a + minLen; b <= s1; ++b)
        {
            // Matching ends, stable surroundings, and a small preference for longer loops.
            const double cost = distance (a, b) + 0.5 * (stability[(size_t) a] + stability[(size_t) b])
                              - 1.5 * (double) (b - a) / span;
            if (cost < bestCost) { bestCost = cost; best = { frac (a), frac (b), (float) cost }; }
        }
    return best;
}

LoopFinder::Loop LoopFinder::snap (double start, double end) const
{
    if (end < start) std::swap (start, end);
    Loop out { start, end, 0.0f };
    if (F < 8) return out;
    const double framesPerSec = m.sampleRate / m.hop;
    const int a0 = frameOf (start), b0 = frameOf (end);
    // Search start and end together: start within ~60 ms, end within +-15 % of the loop length
    // (at least +-60 ms). The user's own points are among the candidates, so snapping never makes
    // the match worse.
    const int r = std::max (1, (int) (0.06 * framesPerSec));
    const int re = std::max (r, (int) (0.15 * std::max (4, b0 - a0)));
    auto cost = [&] (int a, int b) { return distance (a, b) + 0.5f * (stability[(size_t) a] + stability[(size_t) b]); };
    int bestA = a0, bestB = std::max (b0, a0 + 4);
    float bestCost = (bestB < F) ? cost (bestA, std::min (bestB, F - 1)) : std::numeric_limits<float>::max();
    for (int a = std::max (0, a0 - r); a <= std::min (F - 1, a0 + r); ++a)
        for (int b = std::max (a + 4, b0 - re); b <= std::min (F - 1, b0 + re); ++b)
        {
            const float c = cost (a, b);
            if (c < bestCost) { bestCost = c; bestA = a; bestB = b; }
        }
    out.start = frac (bestA);
    out.end = frac (std::min (bestB, F - 1));
    out.cost = bestCost;
    return out;
}
}
