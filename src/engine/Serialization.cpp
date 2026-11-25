#include "Serialization.h"
#include <cmath>
#include <algorithm>

namespace spectra
{
namespace
{
constexpr double twoPi = 6.283185307179586476925286766559;
constexpr int magic = 0x444d5053;   // "SPMD"
constexpr int version = 2;
constexpr double ratioPerOctave = 65535.0 / 20.0;   // log2 ratio in [-8, 12]

inline int16_t quantAmp (float a)  { return (int16_t) std::clamp ((int) std::lround (20.0 * std::log10 (std::max (a, 1e-7f)) * 32.0), -32767, 32767); }
inline float deqAmp (int q)        { return (float) std::pow (10.0, q / 32.0 / 20.0); }
inline uint16_t quantRatio (float r) { return (uint16_t) std::clamp ((int) std::lround ((std::log2 (std::max (r, 1e-6f)) + 8.0) * ratioPerOctave), 0, 65535); }
inline float deqRatio (int q)      { return (float) std::pow (2.0, q / ratioPerOctave - 8.0); }
inline int quantPhase (double p)   { return (int) std::lround (p / twoPi * 256.0) & 255; }
inline float deqPhase (int q)      { const double p = (q & 255) * twoPi / 256.0; return (float) (p > juce::MathConstants<double>::pi ? p - twoPi : p); }
inline uint8_t quantNoise (float v){ return v <= 0.0f ? 0 : (uint8_t) std::clamp ((int) std::lround ((20.0 * std::log10 (v) + 120.0) * 2.0), 0, 255); }
inline float deqNoise (int q)      { return q == 0 ? 0.0f : (float) std::pow (10.0, (q / 2.0 - 120.0) / 20.0); }
}

void computeDerived (Model& m)
{
    for (int c = 0; c < m.numChannels; ++c)
    {
        auto& cm = m.ch[c];
        const int F = cm.numFrames, S = cm.numSlots;
        cm.activeEnd.assign ((size_t) F, 0);
        for (int f = 0; f < F; ++f)
        {
            int hi = 0;
            for (int s = S - 1; s >= 0; --s)
                if (cm.amp[(size_t) f * S + s] > 0.0f || (f + 1 < F && cm.amp[(size_t) (f + 1) * S + s] > 0.0f)) { hi = s + 1; break; }
            cm.activeEnd[(size_t) f] = (uint16_t) hi;
        }

        // Formant envelope: a piecewise-linear line (dB over log frequency) through the partials that
        // are local maxima within half a harmonic spacing, so it follows the formant peaks without
        // dipping between harmonics.
        const int E = ChannelModel::formantPoints;
        const double lo = std::log2 ((double) ChannelModel::formantMinHz);
        const double step = (std::log2 ((double) ChannelModel::formantMaxHz) - lo) / (E - 1);
        cm.formant.assign ((size_t) F * E, -120.0f);
        std::vector<std::pair<float, float>> pts, peaks;   // (Hz, dB)
        for (int f = 0; f < F; ++f)
        {
            pts.clear(); peaks.clear();
            for (int s = 0; s < S; ++s)
            {
                const size_t idx = (size_t) f * S + s;
                if (cm.amp[idx] > 0.0f && cm.ratio[idx] > 0.0f)
                    pts.push_back ({ (float) (cm.ratio[idx] * m.f0), (float) (20.0 * std::log10 ((double) cm.amp[idx])) });
            }
            if (pts.empty()) continue;
            std::sort (pts.begin(), pts.end());
            for (size_t i = 0; i < pts.size(); ++i)
            {
                const float reach = m.pitched ? 0.5f * (float) m.f0 : 0.1f * pts[i].first;
                bool isMax = true;
                for (size_t j = i; j-- > 0 && pts[i].first - pts[j].first < reach && isMax;) isMax = pts[j].second <= pts[i].second;
                for (size_t j = i + 1; j < pts.size() && pts[j].first - pts[i].first < reach && isMax; ++j) isMax = pts[j].second < pts[i].second;
                if (isMax) peaks.push_back (pts[i]);
            }
            float* row = cm.formant.data() + (size_t) f * E;
            size_t k = 0;
            for (int e = 0; e < E; ++e)
            {
                const double g = std::pow (2.0, lo + e * step);
                while (k + 1 < peaks.size() && peaks[k + 1].first < g) ++k;
                if (g <= peaks.front().first)     row[e] = peaks.front().second;
                else if (k + 1 >= peaks.size())   row[e] = peaks.back().second;
                else
                {
                    const double x0 = std::log2 ((double) peaks[k].first), x1 = std::log2 ((double) peaks[k + 1].first);
                    const double t = std::clamp ((std::log2 (g) - x0) / std::max (1e-9, x1 - x0), 0.0, 1.0);
                    row[e] = (float) (peaks[k].second + t * (peaks[k + 1].second - peaks[k].second));
                }
            }
        }
    }
}

juce::MemoryBlock serialiseModel (const Model& m)
{
    juce::MemoryOutputStream raw;
    raw.writeInt (magic);
    raw.writeInt (version);
    raw.writeDouble (m.sampleRate);
    raw.writeDouble (m.f0);
    raw.writeInt (m.N); raw.writeInt (m.hop); raw.writeInt (m.noiseN); raw.writeInt (m.noiseHop);
    raw.writeInt (m.numSamples);
    raw.writeBool (m.pitched);
    raw.writeInt (m.numBands);
    for (int b = 0; b < m.numBands; ++b) { raw.writeFloat (m.bandCentreHz[(size_t) b]); raw.writeFloat (m.bandCoherence[(size_t) b]); }
    raw.writeInt (m.transientLength);
    raw.writeInt (m.transientFade);
    raw.writeInt (m.numChannels);

    const double dtCycles = m.hop / m.sampleRate * m.f0;   // cycles of ratio 1.0 per frame
    for (int c = 0; c < m.numChannels; ++c)
    {
        const auto& cm = m.ch[c];
        const int F = cm.numFrames, S = cm.numSlots;
        raw.writeInt (F);
        raw.writeInt (S);
        for (int s = 0; s < S; ++s)
        {
            // Runs of active frames for this slot.
            std::vector<std::pair<int, int>> runs;
            for (int f = 0; f < F;)
            {
                if (cm.a (f, s) <= 0.0f) { ++f; continue; }
                const int start = f;
                while (f < F && cm.a (f, s) > 0.0f) ++f;
                runs.push_back ({ start, f - start });
            }
            raw.writeCompressedInt ((int) runs.size());
            int prevEnd = 0;
            for (auto [start, len] : runs)
            {
                raw.writeCompressedInt (start - prevEnd);
                raw.writeCompressedInt (len);
                prevEnd = start + len;
                int pa = 0, pr = 0;
                double decodedPhase = 0.0;
                float decodedRatio = 0.0f;
                for (int i = 0; i < len; ++i)
                {
                    const int f = start + i;
                    const int qa = quantAmp (cm.a (f, s)), qr = quantRatio (std::max (cm.r (f, s), 1e-6f));
                    raw.writeShort ((short) (qa - pa));
                    raw.writeShort ((short) (qr - pr));
                    pa = qa; pr = qr;
                    // Phase residual against the prediction from the previous decoded phase and ratio.
                    const int qp = quantPhase (cm.ph (f, s));
                    const int predicted = i == 0 ? 0 : quantPhase (decodedPhase + twoPi * decodedRatio * dtCycles);
                    const int resid = (qp - predicted) & 255;
                    raw.writeByte ((char) resid);
                    decodedPhase = deqPhase ((predicted + resid) & 255);
                    decodedRatio = deqRatio (qr);
                }
            }
        }
        raw.writeInt (cm.numNoiseFrames);
        uint8_t prev = 0;
        for (int b = 0; b < m.numBands; ++b)
            for (int nf = 0; nf < cm.numNoiseFrames; ++nf)
            {
                const uint8_t q = quantNoise (cm.noise[(size_t) nf * m.numBands + b]);
                raw.writeByte ((char) (uint8_t) (q - prev));
                prev = q;
            }
        float peak = 1e-9f;
        for (float v : cm.transient) peak = std::max (peak, std::abs (v));
        raw.writeFloat (peak);
        raw.writeInt ((int) cm.transient.size());
        for (float v : cm.transient) raw.writeShort ((short) std::lround (v / peak * 32767.0f));
    }

    juce::MemoryOutputStream zipped;
    {
        juce::GZIPCompressorOutputStream gz (zipped, 9);
        gz.write (raw.getData(), raw.getDataSize());
    }
    return zipped.getMemoryBlock();
}

std::unique_ptr<Model> deserialiseModel (const void* data, size_t size)
{
    juce::MemoryInputStream zin (data, size, false);
    juce::GZIPDecompressorInputStream gz (zin);
    juce::MemoryBlock rawBlock;
    gz.readIntoMemoryBlock (rawBlock);
    juce::MemoryInputStream in (rawBlock, false);
    if (in.readInt() != magic || in.readInt() != version) return nullptr;

    auto m = std::make_unique<Model>();
    m->sampleRate = in.readDouble();
    m->f0 = in.readDouble();
    m->N = in.readInt(); m->hop = in.readInt(); m->noiseN = in.readInt(); m->noiseHop = in.readInt();
    m->numSamples = in.readInt();
    m->pitched = in.readBool();
    m->numBands = in.readInt();
    if (m->sampleRate < 8000 || m->sampleRate > 400000 || m->hop <= 0 || m->numBands < 0 || m->numBands > 1024) return nullptr;
    m->bandCentreHz.resize ((size_t) m->numBands);
    m->bandCoherence.resize ((size_t) m->numBands);
    for (int b = 0; b < m->numBands; ++b) { m->bandCentreHz[(size_t) b] = in.readFloat(); m->bandCoherence[(size_t) b] = in.readFloat(); }
    m->transientLength = in.readInt();
    m->transientFade = in.readInt();
    m->numChannels = in.readInt();
    if (m->numChannels < 1 || m->numChannels > 2) return nullptr;

    const double dtCycles = m->hop / m->sampleRate * m->f0;
    for (int c = 0; c < m->numChannels; ++c)
    {
        auto& cm = m->ch[c];
        const int F = in.readInt(), S = in.readInt();
        if (F < 0 || F > 200000 || S < 0 || S > 512) return nullptr;
        cm.numFrames = F; cm.numSlots = S;
        cm.amp.assign ((size_t) F * S, 0.0f);
        cm.ratio.assign ((size_t) F * S, 0.0f);
        cm.phase.assign ((size_t) F * S, 0.0f);
        for (int s = 0; s < S; ++s)
        {
            const int numRuns = in.readCompressedInt();
            int prevEnd = 0;
            for (int r = 0; r < numRuns; ++r)
            {
                const int start = prevEnd + in.readCompressedInt();
                const int len = in.readCompressedInt();
                if (start < 0 || len < 0 || start + len > F) return nullptr;
                prevEnd = start + len;
                int pa = 0, pr = 0;
                double decodedPhase = 0.0;
                float decodedRatio = 0.0f;
                for (int i = 0; i < len; ++i)
                {
                    const size_t idx = (size_t) (start + i) * S + s;
                    pa += in.readShort();
                    pr = (pr + (uint16_t) in.readShort()) & 0xffff;
                    const int resid = (uint8_t) in.readByte();
                    const int predicted = i == 0 ? 0 : quantPhase (decodedPhase + twoPi * decodedRatio * dtCycles);
                    cm.amp[idx] = deqAmp (pa);
                    cm.ratio[idx] = deqRatio (pr);
                    decodedPhase = deqPhase ((predicted + resid) & 255);
                    decodedRatio = cm.ratio[idx];
                    cm.phase[idx] = (float) decodedPhase;
                }
            }
        }
        // Ratios of silent frames next to a partial (used for fade-in / fade-out segments).
        for (int s = 0; s < S; ++s)
            for (int f = 0; f < F; ++f)
            {
                const size_t idx = (size_t) f * S + s;
                if (cm.amp[idx] > 0.0f) continue;
                if (f + 1 < F && cm.amp[idx + S] > 0.0f) cm.ratio[idx] = cm.ratio[idx + S];
            }

        cm.numNoiseFrames = in.readInt();
        if (cm.numNoiseFrames < 0 || cm.numNoiseFrames > 2000000) return nullptr;
        cm.noise.assign ((size_t) cm.numNoiseFrames * m->numBands, 0.0f);
        uint8_t prev = 0;
        for (int b = 0; b < m->numBands; ++b)
            for (int nf = 0; nf < cm.numNoiseFrames; ++nf)
            {
                prev = (uint8_t) (prev + (uint8_t) in.readByte());
                cm.noise[(size_t) nf * m->numBands + b] = deqNoise (prev);
            }
        const float peak = in.readFloat();
        const int tl = in.readInt();
        if (tl < 0 || tl > 10000000) return nullptr;
        cm.transient.resize ((size_t) tl);
        for (int i = 0; i < tl; ++i) cm.transient[(size_t) i] = in.readShort() / 32767.0f * peak;
        if (in.isExhausted() && c + 1 < m->numChannels) return nullptr;
    }
    computeDerived (*m);
    return m;
}
}
