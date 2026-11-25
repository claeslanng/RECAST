#include "Pitch.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>

namespace spectra
{
double hzToMidi (double hz)   { return 69.0 + 12.0 * std::log2 (hz / 440.0); }
double midiToHz (double midi) { return 440.0 * std::pow (2.0, (midi - 69.0) / 12.0); }

int louderChannel (const float* const* channels, int numChannels, int numSamples)
{
    int best = 0;
    double bestE = -1.0;
    for (int c = 0; c < numChannels; ++c)
    {
        double e = 0.0;
        for (int i = 0; i < numSamples; ++i)
            e += (double) channels[c][i] * channels[c][i];
        if (e > bestE) { bestE = e; best = c; }
    }
    return best;
}

PitchResult detectPitch (const float* x, int n, double sr, double fmin, double fmax)
{
    PitchResult res;

    // Work at roughly 44.1 kHz resolution regardless of the file rate.
    const int W      = juce::roundToInt (2048.0 * sr / 44100.0);   // integration window
    const int hop    = juce::roundToInt (512.0 * sr / 44100.0);
    const int tauMin = std::max (2, (int) std::floor (sr / fmax));
    const int tauMax = std::min (W - 1, (int) std::ceil (sr / fmin));
    const double threshold = 0.12;

    int order = 1;
    while ((1 << order) < W + tauMax + 1) ++order;
    const int N = 1 << order;
    juce::dsp::FFT fft (order);

    std::vector<float> a ((size_t) N * 2), b ((size_t) N * 2);
    std::vector<double> d ((size_t) tauMax + 1), dn ((size_t) tauMax + 1), cum;

    // Frame RMS, to skip silence.
    const int numFrames = n > W + tauMax ? 1 + (n - W - tauMax) / hop : 0;
    std::vector<double> rms ((size_t) numFrames);
    double maxRms = 1e-12;
    for (int f = 0; f < numFrames; ++f)
    {
        double e = 0.0;
        for (int j = 0; j < W; ++j) { const double v = x[f * hop + j]; e += v * v; }
        rms[(size_t) f] = std::sqrt (e / W);
        maxRms = std::max (maxRms, rms[(size_t) f]);
    }

    std::vector<double> voiced;
    res.track.assign ((size_t) numFrames, 0.0f);

    for (int f = 0; f < numFrames; ++f)
    {
        if (rms[(size_t) f] < maxRms * 0.01)   // more than 40 dB below the loudest frame
            continue;
        ++res.activeFrames;
        const float* s = x + f * hop;

        // Cross term r(tau) = sum_j s[j] * s[j + tau], via FFT correlation.
        std::fill (a.begin(), a.end(), 0.0f);
        std::fill (b.begin(), b.end(), 0.0f);
        for (int j = 0; j < W; ++j)            a[(size_t) j] = s[j];
        for (int j = 0; j < W + tauMax; ++j)   b[(size_t) j] = s[j];
        fft.performRealOnlyForwardTransform (a.data());
        fft.performRealOnlyForwardTransform (b.data());
        // conj(A) * B
        for (int k = 0; k <= N / 2; ++k)
        {
            const float ar = a[(size_t) 2 * k], ai = a[(size_t) 2 * k + 1];
            const float br = b[(size_t) 2 * k], bi = b[(size_t) 2 * k + 1];
            a[(size_t) 2 * k]     = ar * br + ai * bi;
            a[(size_t) 2 * k + 1] = ar * bi - ai * br;
        }
        fft.performRealOnlyInverseTransform (a.data());   // JUCE scales the inverse by 1/N

        // Energy terms via running sums.
        double e0 = 0.0;
        for (int j = 0; j < W; ++j) e0 += (double) s[j] * s[j];
        double eTau = e0;
        d[0] = 0.0;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            eTau += (double) s[tau + W - 1] * s[tau + W - 1] - (double) s[tau - 1] * s[tau - 1];
            d[(size_t) tau] = std::max (0.0, e0 + eTau - 2.0 * a[(size_t) tau]);
        }

        // Cumulative-mean-normalised difference.
        dn[0] = 1.0;
        double run = 0.0;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            run += d[(size_t) tau];
            dn[(size_t) tau] = run > 0.0 ? d[(size_t) tau] * tau / run : 1.0;
        }

        // First dip below threshold (then walk to its local minimum).
        int best = -1;
        for (int tau = tauMin; tau < tauMax; ++tau)
        {
            if (dn[(size_t) tau] < threshold)
            {
                while (tau + 1 < tauMax && dn[(size_t) tau + 1] < dn[(size_t) tau]) ++tau;
                best = tau;
                break;
            }
        }
        if (best < 0)
            continue;

        // Parabolic interpolation.
        double t = best;
        if (best > tauMin && best < tauMax - 1)
        {
            const double y0 = dn[(size_t) best - 1], y1 = dn[(size_t) best], y2 = dn[(size_t) best + 1];
            const double den = y0 - 2.0 * y1 + y2;
            if (std::abs (den) > 1e-12)
                t += 0.5 * (y0 - y2) / den;
        }
        const double hz = sr / t;
        if (hz >= fmin && hz <= fmax)
        {
            voiced.push_back (hz);
            res.track[(size_t) f] = (float) hz;
        }
    }

    res.voicedFrames = (int) voiced.size();
    // Pitched if enough frames agree there is a period.
    if (res.voicedFrames >= 5 && res.voicedFrames >= 0.15 * res.activeFrames)
    {
        std::sort (voiced.begin(), voiced.end());
        const size_t m = voiced.size();
        res.f0 = (m % 2) ? voiced[m / 2] : 0.5 * (voiced[m / 2 - 1] + voiced[m / 2]);
        res.pitched = true;
    }
    return res;
}
}
