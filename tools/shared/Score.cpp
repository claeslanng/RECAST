#include "Score.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <map>
#include <algorithm>

namespace spectra::score
{
namespace
{
constexpr double twoPi = 6.283185307179586476925286766559;
constexpr int SR = 44100;

int log2Int (int n) { int o = 0; while ((1 << o) < n) ++o; return o; }

/** |STFT|^2 averaged over channels: [bin][frame], librosa.stft(center=True, pad_mode='constant'). */
Matrix stftPower (const juce::AudioBuffer<float>& y, int nfft, int hop)
{
    const int n = y.getNumSamples(), chans = y.getNumChannels();
    const int frames = 1 + n / hop, bins = nfft / 2 + 1;
    Matrix P ((size_t) bins, std::vector<double> ((size_t) frames, 0.0));
    juce::dsp::FFT fft (log2Int (nfft));
    std::vector<float> w ((size_t) nfft), buf ((size_t) nfft * 2);
    for (int i = 0; i < nfft; ++i) w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (twoPi * i / nfft));
    for (int c = 0; c < chans; ++c)
    {
        const float* x = y.getReadPointer (c);
        for (int t = 0; t < frames; ++t)
        {
            std::fill (buf.begin(), buf.end(), 0.0f);
            const int start = t * hop - nfft / 2;
            for (int j = 0; j < nfft; ++j)
            {
                const int i = start + j;
                if (i >= 0 && i < n) buf[(size_t) j] = x[i] * w[(size_t) j];
            }
            fft.performRealOnlyForwardTransform (buf.data(), true);
            for (int k = 0; k < bins; ++k)
            {
                const double re = buf[(size_t) 2 * k], im = buf[(size_t) 2 * k + 1];
                P[(size_t) k][(size_t) t] += re * re + im * im;
            }
        }
    }
    for (auto& row : P) for (auto& v : row) v /= chans;
    return P;
}

double hzToMel (double f)
{
    const double fsp = 200.0 / 3.0, minLogHz = 1000.0, minLogMel = minLogHz / fsp, logstep = std::log (6.4) / 27.0;
    return f >= minLogHz ? minLogMel + std::log (f / minLogHz) / logstep : f / fsp;
}

double melToHz (double m)
{
    const double fsp = 200.0 / 3.0, minLogHz = 1000.0, minLogMel = minLogHz / fsp, logstep = std::log (6.4) / 27.0;
    return m >= minLogMel ? minLogHz * std::exp (logstep * (m - minLogMel)) : fsp * m;
}

const Matrix& melFilters (double sr, int nfft)
{
    static std::map<std::pair<int, int>, Matrix> cache;
    auto key = std::make_pair ((int) sr, nfft);
    auto it = cache.find (key);
    if (it != cache.end()) return it->second;

    const int nMels = nfft >= 1024 ? 96 : 64, bins = nfft / 2 + 1;
    const double fmin = 30.0, fmax = sr / 2.0;
    std::vector<double> melF ((size_t) nMels + 2);
    const double m0 = hzToMel (fmin), m1 = hzToMel (fmax);
    for (int i = 0; i < nMels + 2; ++i) melF[(size_t) i] = melToHz (m0 + (m1 - m0) * i / (nMels + 1));
    Matrix W ((size_t) nMels, std::vector<double> ((size_t) bins, 0.0));
    for (int i = 0; i < nMels; ++i)
    {
        const double fd0 = melF[(size_t) i + 1] - melF[(size_t) i], fd1 = melF[(size_t) i + 2] - melF[(size_t) i + 1];
        const double enorm = 2.0 / (melF[(size_t) i + 2] - melF[(size_t) i]);
        for (int k = 0; k < bins; ++k)
        {
            const double f = sr / 2.0 * k / (bins - 1);
            const double lower = (f - melF[(size_t) i]) / fd0;
            const double upper = (melF[(size_t) i + 2] - f) / fd1;
            W[(size_t) i][(size_t) k] = std::max (0.0, std::min (lower, upper)) * enorm;
        }
    }
    return cache[key] = std::move (W);
}

Matrix melPower (const juce::AudioBuffer<float>& y, double sr, int nfft, int hop)
{
    const Matrix P = stftPower (y, nfft, hop);
    const Matrix& W = melFilters (sr, nfft);
    const size_t frames = P[0].size();
    Matrix M (W.size(), std::vector<double> (frames, 0.0));
    for (size_t i = 0; i < W.size(); ++i)
        for (size_t k = 0; k < P.size(); ++k)
        {
            const double w = W[i][k];
            if (w == 0.0) continue;
            for (size_t t = 0; t < frames; ++t) M[i][t] += w * P[k][t];
        }
    return M;
}

Matrix linPower (const juce::AudioBuffer<float>& y, double sr, double fmax = 12000.0)
{
    const int nfft = 4096 * (int) sr / SR;
    Matrix P = stftPower (y, nfft, nfft / 4);
    const int kmax = (int) (fmax / (sr / nfft));
    P.resize ((size_t) kmax);
    return P;
}

std::vector<double> envPower (const juce::AudioBuffer<float>& y, int frame, int hop)
{
    const int n = y.getNumSamples(), chans = y.getNumChannels();
    std::vector<double> p ((size_t) n + (size_t) frame, 0.0);
    for (int i = 0; i < n; ++i)
    {
        double s = 0.0;
        for (int c = 0; c < chans; ++c) { const double v = y.getSample (c, i); s += v * v; }
        p[(size_t) (i + frame / 2)] = s / chans;
    }
    const int nf = 1 + ((int) p.size() - frame) / hop;
    std::vector<double> out ((size_t) nf);
    for (int f = 0; f < nf; ++f)
    {
        double s = 0.0;
        for (int j = 0; j < frame; ++j) s += p[(size_t) (f * hop + j)];
        out[(size_t) f] = s / frame;
    }
    return out;
}

double dbErr (const std::vector<const std::vector<double>*>& T, const std::vector<const std::vector<double>*>& R,
              double floorDb, double active)
{
    double ref = 1e-20;
    for (auto* row : T) for (double v : *row) ref = std::max (ref, v);
    ref += 1e-20;
    double sum = 0.0;
    long long cnt = 0;
    for (size_t r = 0; r < T.size(); ++r)
    {
        const auto& t = *T[r];
        const auto& q = *R[r];
        const size_t len = std::min (t.size(), q.size());
        for (size_t i = 0; i < len; ++i)
        {
            const double td = std::max (10.0 * std::log10 (t[i] / ref + 1e-20), -floorDb);
            const double rd = std::max (10.0 * std::log10 (q[i] / ref + 1e-20), -floorDb);
            if (td > -active || rd > -active) { sum += std::abs (td - rd); ++cnt; }
        }
    }
    return cnt > 0 ? sum / (double) cnt : 0.0;
}

double dbErr (const Matrix& T, const Matrix& R, double floorDb = 80, double active = 60)
{
    std::vector<const std::vector<double>*> a, b;
    for (auto& r : T) a.push_back (&r);
    for (auto& r : R) b.push_back (&r);
    return dbErr (a, b, floorDb, active);
}
}

Target::Target (const juce::AudioBuffer<float>& y, double rate) : sr (rate), n (y.getNumSamples())
{
    const int s = (int) sr;
    fine   = melPower (y, sr, 2048 * s / SR, 512 * s / SR);
    coarse = melPower (y, sr, 512 * s / SR, 128 * s / SR);
    env    = envPower (y, 1024 * s / SR, 256 * s / SR);
    detail = linPower (y, sr);
}

Result Target::score (const juce::AudioBuffer<float>& r) const
{
    const int s = (int) sr;
    Result res;
    res.tone   = dbErr (fine,   melPower (r, sr, 2048 * s / SR, 512 * s / SR));
    res.attack = dbErr (coarse, melPower (r, sr, 512 * s / SR, 128 * s / SR));
    {
        const auto e = envPower (r, 1024 * s / SR, 256 * s / SR);
        res.envelope = dbErr ({ &env }, { &e }, 60, 50);
    }
    res.detail = dbErr (detail, linPower (r, sr), 70, 50);
    res.D = 0.25 * (res.tone + res.attack + res.envelope + res.detail);
    res.score = 100.0 * std::pow (2.0, -res.D / 6.0);
    return res;
}
}
