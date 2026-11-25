#include "Synth.h"
#include "Analysis.h"
#include <algorithm>
#include <cmath>

namespace spectra
{
namespace
{
constexpr double twoPi = 6.283185307179586476925286766559;

inline uint32_t xorshift (uint32_t& s) noexcept
{
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return s;
}
}

void NoiseBank::prepare (double outRate)
{
    rate = outRate;
    Ns = detail::noiseFftFor (outRate);
    Hs = Ns / 2;   // sine window at 50 % overlap: constant noise power, half the FFTs of 75 %
    order = 0;
    while ((1 << order) < Ns) ++order;
    fft = std::make_unique<juce::dsp::FFT> (order);
    window.resize ((size_t) Ns);
    double s2 = 0.0;
    for (int i = 0; i < Ns; ++i)
    {
        window[(size_t) i] = (float) std::sin (0.5 * twoPi * i / Ns);
        s2 += (double) window[(size_t) i] * window[(size_t) i];
    }
    // Per-bin magnitude for "white noise of variance q" after windowed overlap-add (see Analysis step 7).
    scale = std::sqrt ((double) Ns * Hs / s2);
    for (int c = 0; c < 2; ++c)
    {
        acc[c].assign ((size_t) Ns, 0.0f);
        ready[c].assign ((size_t) Hs, 0.0f);
        mag[c].assign ((size_t) Ns / 2 + 1, 0.0f);
    }
    buf.assign ((size_t) Ns * 2, 0.0f);
    specL.assign ((size_t) Ns + 2, 0.0f);
    specRv.assign ((size_t) Ns + 2, 0.0f);
    coh.assign ((size_t) Ns / 2 + 1, 1.0f);
    reset (1);
}

void NoiseBank::reset (uint32_t seed)
{
    for (int c = 0; c < 2; ++c)
    {
        std::fill (acc[c].begin(), acc[c].end(), 0.0f);
        std::fill (ready[c].begin(), ready[c].end(), 0.0f);
    }
    readyPos = readyLen = 0;
    primed = false;
    rng = seed * 2654435761u + 12345u;
    if (rng == 0) rng = 1;
    lastGain = -1.0f;
}

void NoiseBank::binMagnitudes (const Model& m, double time, double freqScale, float weight, bool accumulate) noexcept
{
    const int B = m.numBands;
    const int half = Ns / 2;
    const int chans = m.numChannels;
    if (! accumulate)
        for (int c = 0; c < 2; ++c) std::fill (mag[c].begin(), mag[c].end(), 0.0f);
    if (B == 0 || weight <= 0.0f) return;

    // Envelope at this time (linear interpolation between noise frames, 0 outside the sound).
    const double nf = m.timeToNoiseFrame (time);
    const int NF = m.ch[0].numNoiseFrames;
    const float rateScale = (float) (std::sqrt (rate / m.sampleRate) * scale) * weight;
    float bandVal[2][256];
    const int Bc = std::min (B, 256);
    const int f0 = (int) std::floor (nf);
    const float fr = (float) (nf - f0);
    for (int c = 0; c < chans; ++c)
    {
        const auto& nz = m.ch[c].noise;
        for (int b = 0; b < Bc; ++b)
        {
            auto at = [&] (int f) -> float { return (f >= 0 && f < NF) ? nz[(size_t) f * B + b] : 0.0f; };
            bandVal[c][b] = (at (f0) + fr * (at (f0 + 1) - at (f0))) * rateScale;
        }
    }

    // Spread band values over bins (linear in band index between band centres).
    const auto& centres = m.bandCentreHz;
    int band = 0;
    for (int k = 0; k <= half; ++k)
    {
        const double fHz = k * rate / Ns / freqScale;
        while (band + 1 < Bc && centres[(size_t) band + 1] <= fHz) ++band;
        float v[2] = { 0.0f, 0.0f };
        if (fHz <= centres[0])
            for (int c = 0; c < chans; ++c) v[c] = bandVal[c][0];
        else if (band + 1 >= Bc)
            for (int c = 0; c < chans; ++c) v[c] = fHz > m.sampleRate * 0.5 ? 0.0f : bandVal[c][Bc - 1];
        else
        {
            const float t = (float) ((fHz - centres[(size_t) band]) / (centres[(size_t) band + 1] - centres[(size_t) band]));
            for (int c = 0; c < chans; ++c) v[c] = bandVal[c][band] + t * (bandVal[c][band + 1] - bandVal[c][band]);
        }
        if (chans == 1) v[1] = v[0];
        mag[0][(size_t) k] += v[0];
        mag[1][(size_t) k] += v[1];
        if (! accumulate)
            coh[(size_t) k] = chans > 1 ? m.bandCoherence[(size_t) std::min (band, Bc - 1)] : 1.0f;
    }
}

void NoiseBank::synthFrame (const Model& m, const Ctx& ctx, double centreTime) noexcept
{
    const int chans = m.numChannels;
    const int half = Ns / 2;

    // Envelope: model A, blended with the loop-start side during a loop crossfade and with B when morphing.
    const float x = ctx.xfade;
    binMagnitudes (m, centreTime, ctx.freqScale, 1.0f - x, false);
    if (x > 0.0f)
        binMagnitudes (m, centreTime - ctx.loopTimeOffset, ctx.freqScale, x, true);
    if (ctx.modelB != nullptr && ctx.morph > 0.0f)
    {
        for (int c = 0; c < 2; ++c)
            for (auto& v : mag[c]) v *= 1.0f - ctx.morph;
        binMagnitudes (*ctx.modelB, centreTime * ctx.timeScaleB, ctx.freqScale * ctx.freqScaleB, ctx.morph, true);
    }

    // Random phases; the right channel is partly correlated with the left as measured.
    const auto& tab = SinCosTable::instance();
    auto randomUnit = [&] (float& re, float& im)
    {
        const uint32_t r = xorshift (rng);
        const int idx = (int) (r >> 19);          // 13 bits: 0 .. 8191 over the full circle
        if (idx < SinCosTable::size) { re = tab.c[idx]; im = tab.s[idx]; }
        else { re = -tab.c[idx - SinCosTable::size]; im = -tab.s[idx - SinCosTable::size]; }
    };
    float* specR = chans > 1 ? specRv.data() : nullptr;

    for (int k = 0; k <= half; ++k)
    {
        float ur, ui;
        randomUnit (ur, ui);
        if (k == 0 || k == half) { ur = ur >= 0 ? 1.0f : -1.0f; ui = 0.0f; }
        specL[(size_t) 2 * k] = mag[0][(size_t) k] * ur;
        specL[(size_t) 2 * k + 1] = mag[0][(size_t) k] * ui;
        if (specR != nullptr)
        {
            float vr, vi;
            randomUnit (vr, vi);
            if (k == 0 || k == half) { vr = vr >= 0 ? 1.0f : -1.0f; vi = 0.0f; }
            const float cc = coh[(size_t) k];
            const float sc = std::sqrt (std::max (0.0f, 1.0f - cc * cc));
            specR[2 * k] = mag[1][(size_t) k] * (cc * ur + sc * vr);
            specR[2 * k + 1] = mag[1][(size_t) k] * (cc * ui + sc * vi);
        }
    }

    for (int c = 0; c < chans; ++c)
    {
        const float* src = c == 0 ? specL.data() : specR;
        std::fill (buf.begin(), buf.end(), 0.0f);
        std::copy (src, src + (half + 1) * 2, buf.begin());
        fft->performRealOnlyInverseTransform (buf.data());
        auto& a = acc[c];
        for (int j = 0; j < Ns; ++j) a[(size_t) j] += buf[(size_t) j] * window[(size_t) j];
    }
}

void NoiseBank::render (const Model& m, const Ctx& ctx, float* outL, float* outR, int num) noexcept
{
    if (! fft) return;
    if (ctx.gain <= 0.0f && lastGain <= 0.0f)
    {
        // Silent: skip synthesis entirely and re-prime when the noise comes back.
        primed = false;
        readyPos = readyLen = 0;
        for (int c = 0; c < 2; ++c) std::fill (acc[c].begin(), acc[c].end(), 0.0f);
        lastGain = 0.0f;
        return;
    }
    const int chans = (outR != nullptr && m.numChannels > 1) ? 2 : 1;

    auto emit = [&] (double centreTime)
    {
        synthFrame (m, ctx, centreTime);
        for (int c = 0; c < chans; ++c)
        {
            auto& a = acc[c];
            std::copy (a.begin(), a.begin() + Hs, ready[c].begin());
            std::copy (a.begin() + Hs, a.end(), a.begin());
            std::fill (a.end() - Hs, a.end(), 0.0f);
        }
        readyPos = 0;
        readyLen = Hs;
    };

    if (! primed)
    {
        // Pre-fill the overlap-add with the frames that would have started before now.
        for (int k = Ns / Hs - 1; k >= 1; --k)
            emit (ctx.timeNow + (Ns / 2 - k * Hs) * ctx.secondsPerSample);
        readyPos = readyLen = 0;
        primed = true;
    }

    const float g0 = lastGain < 0.0f ? ctx.gain : lastGain;
    const float dg = (ctx.gain - g0) / (float) std::max (1, num);
    int done = 0;
    while (done < num)
    {
        if (readyPos >= readyLen)
            emit (ctx.timeNow + (done + Ns / 2) * ctx.secondsPerSample);
        const int n = std::min (num - done, readyLen - readyPos);
        for (int i = 0; i < n; ++i)
        {
            const float g = g0 + dg * (float) (done + i);
            outL[done + i] += g * ready[0][(size_t) (readyPos + i)];
            if (chans > 1) outR[done + i] += g * ready[1][(size_t) (readyPos + i)];
        }
        readyPos += n;
        done += n;
    }
    lastGain = ctx.gain;
}
}
