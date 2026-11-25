#include "Proto.h"
#include "engine/Analysis.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <random>

namespace spectra::proto
{
namespace
{
constexpr double twoPi = 6.283185307179586476925286766559;

/** scipy.ndimage.uniform_filter1d with mode='reflect' (half-sample symmetric). */
void uniformFilter (std::vector<double>& v, int size)
{
    const int n = (int) v.size(), r = size / 2;
    std::vector<double> out ((size_t) n);
    auto at = [&] (int i)
    {
        while (i < 0 || i >= n) i = i < 0 ? -i - 1 : 2 * n - i - 1;
        return v[(size_t) i];
    };
    for (int i = 0; i < n; ++i)
    {
        double s = 0.0;
        for (int j = -r; j <= r; ++j) s += at (i + j);
        out[(size_t) i] = s / size;
    }
    v.swap (out);
}

}

/** noise_channel(): STFT 1024 / hop 256, smooth |Z|^2 over 9 bins and 3 frames, random phase, ISTFT. */
std::vector<float> noiseChannel (const std::vector<float>& r, uint32_t seed)
{
    const int N = 1024, H = 256, bins = N / 2 + 1, n = (int) r.size();
    std::vector<double> xp ((size_t) n + N, 0.0);
    for (int i = 0; i < n; ++i) xp[(size_t) (i + N / 2)] = r[(size_t) i];
    const int extra = ((int) xp.size() - N) % H;
    if (extra != 0) xp.resize (xp.size() + (size_t) (H - extra), 0.0);
    const int frames = 1 + ((int) xp.size() - N) / H;

    juce::dsp::FFT fft (10);
    std::vector<float> w ((size_t) N), buf ((size_t) N * 2);
    for (int i = 0; i < N; ++i) w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (twoPi * i / N));

    std::vector<std::vector<double>> P ((size_t) frames, std::vector<double> ((size_t) bins));
    for (int t = 0; t < frames; ++t)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int j = 0; j < N; ++j) buf[(size_t) j] = (float) xp[(size_t) (t * H + j)] * w[(size_t) j];
        fft.performRealOnlyForwardTransform (buf.data(), true);
        for (int k = 0; k < bins; ++k)
            P[(size_t) t][(size_t) k] = (double) buf[(size_t) 2 * k] * buf[(size_t) 2 * k] + (double) buf[(size_t) 2 * k + 1] * buf[(size_t) 2 * k + 1];
    }
    for (auto& row : P) uniformFilter (row, 9);
    for (int k = 0; k < bins; ++k)
    {
        std::vector<double> col ((size_t) frames);
        for (int t = 0; t < frames; ++t) col[(size_t) t] = P[(size_t) t][(size_t) k];
        uniformFilter (col, 3);
        for (int t = 0; t < frames; ++t) P[(size_t) t][(size_t) k] = col[(size_t) t];
    }

    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> uni (0.0, 1.0);
    std::vector<double> y (xp.size(), 0.0), norm (xp.size(), 0.0);
    for (int t = 0; t < frames; ++t)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int k = 0; k < bins; ++k)
        {
            const double m = std::sqrt (std::max (P[(size_t) t][(size_t) k], 0.0));
            const double ph = twoPi * uni (rng);
            buf[(size_t) 2 * k] = (float) (m * std::cos (ph));
            buf[(size_t) 2 * k + 1] = (k == 0 || k == bins - 1) ? 0.0f : (float) (m * std::sin (ph));
        }
        fft.performRealOnlyInverseTransform (buf.data());
        for (int j = 0; j < N; ++j)
        {
            y[(size_t) (t * H + j)] += buf[(size_t) j] * w[(size_t) j];
            norm[(size_t) (t * H + j)] += (double) w[(size_t) j] * w[(size_t) j];
        }
    }
    std::vector<float> out ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const size_t idx = (size_t) (i + N / 2);
        out[(size_t) i] = norm[idx] > 1e-10 ? (float) (y[idx] / norm[idx]) : 0.0f;
    }
    return out;
}

juce::AudioBuffer<float> spectra (const juce::AudioBuffer<float>& y, double sr, double f0)
{
    const int n = y.getNumSamples();
    juce::AudioBuffer<float> out (y.getNumChannels(), n);
    const int N = f0 < 150.0 ? 4096 : 2048;
    for (int c = 0; c < y.getNumChannels(); ++c)
    {
        const float* x = y.getReadPointer (c);
        const auto peaks = detail::findPeaks (x, n, sr, N, 256);
        const auto s = detail::olaSines (peaks, n, sr, N);
        std::vector<float> r ((size_t) n);
        for (int i = 0; i < n; ++i) r[(size_t) i] = x[i] - s[(size_t) i];
        const auto nz = noiseChannel (r, (uint32_t) c);
        for (int i = 0; i < n; ++i) out.setSample (c, i, s[(size_t) i] + nz[(size_t) i]);
    }
    return out;
}
}
