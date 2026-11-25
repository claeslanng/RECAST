#include "Synth.h"
#include "Pitch.h"
#include "SineKernel.h"
#include <algorithm>
#include <cmath>

namespace spectra
{
namespace
{
constexpr double twoPi = 6.283185307179586476925286766559;
constexpr double pi    = 3.1415926535897932384626433832795;

}

// =================================================================== SinCosTable
SinCosTable::SinCosTable()
{
    for (int i = 0; i < size + 2; ++i)
    {
        const double w = pi * i / size;
        s[i] = (float) std::sin (w);
        c[i] = (float) std::cos (w);
    }
}

void SinCosTable::get (double w, float& sw, float& cw) const noexcept
{
    const double x = std::clamp (w, 0.0, pi) * (size / pi);
    const int i = std::min ((int) x, size - 1);
    const float f = (float) (x - i);
    sw = s[i] + f * (s[i + 1] - s[i]);
    cw = c[i] + f * (c[i + 1] - c[i]);
}

const SinCosTable& SinCosTable::instance()
{
    static const SinCosTable t;
    return t;
}

// =================================================================== SineBank
void SineBank::prepare (int maxSlots)
{
    capacity = (maxSlots + 7) & ~7;
    const int arrays = 7;
    mem.allocate ((size_t) capacity * arrays + 8, true);
    float* base = mem.get();
    while ((reinterpret_cast<uintptr_t> (base) & 31) != 0) ++base;   // 32-byte align for AVX
    re = base; im = re + capacity; amp = im + capacity; cr = amp + capacity;
    ci = cr + capacity; damp = ci + capacity; blurAmp = damp + capacity;
    kernel = bestSineKernel();
    reset();
}

void SineBank::reset()
{
    if (capacity == 0) return;
    std::fill (re, re + capacity, 1.0f);
    std::fill (im, im + capacity, 0.0f);
    std::fill (amp, amp + capacity, 0.0f);
    std::fill (cr, cr + capacity, 1.0f);
    std::fill (ci, ci + capacity, 0.0f);
    std::fill (damp, damp + capacity, 0.0f);
    std::fill (blurAmp, blurAmp + capacity, 0.0f);
    active = 0;
}

void SineBank::render (const Model&, const ChannelModel& cm, const Ctx& c, float* out, int num) noexcept
{
    const int F = cm.numFrames, S = std::min (cm.numSlots, capacity);
    if (F < 2 || S == 0 || num <= 0) return;

    const double lastF = (double) (F - 1);
    const double pe = std::clamp (c.posEnd, 0.0, lastF);
    const int fe = std::min ((int) pe, F - 2);
    const float frac = (float) (pe - fe);
    const int fm = std::min ((int) std::clamp (0.5 * (c.posStart + c.posEnd), 0.0, lastF), F - 1);
    const double ps = std::clamp (c.posStart, 0.0, lastF);
    const int fa = std::min ((int) ps, F - 1);

    const int limit = std::clamp (c.partialLimit, 0, S);
    const int need = std::min (limit, (int) std::max ({ cm.activeEnd[(size_t) fm], cm.activeEnd[(size_t) fe], cm.activeEnd[(size_t) fa] }));
    const int K = std::min (S, std::max (need, active));
    const int K8 = (K + 7) & ~7;
    if (K == 0) return;

    const float* a0 = cm.amp.data() + (size_t) fe * cm.numSlots;
    const float* a1 = a0 + cm.numSlots;
    const float* rr = cm.ratio.data() + (size_t) fm * cm.numSlots;
    const double wNyq = twoPi * 0.45;
    const double wScale = twoPi * c.noteFreq / c.outRate;
    const auto& tab = SinCosTable::instance();
    const float invNum = 1.0f / (float) num;

    int newActive = 0;
    for (int s = 0; s < K; ++s)
    {
        float tgt = 0.0f;
        double w = 0.0;
        const float ratio = rr[s];
        if (s < limit && ratio > 0.0f)
        {
            tgt = a0[s] + (a1[s] - a0[s]) * frac;
            double stretch = 1.0;
            if (c.inharmB != 0.0f)
                stretch = std::sqrt (std::max (0.25, 1.0 + (double) c.inharmB * ratio * ratio));
            w = wScale * ratio * stretch;
            if (w >= wNyq) tgt = 0.0f;
            tgt *= c.gain;
            if (c.formantGain != nullptr) tgt *= c.formantGain[s];
        }
        if (c.blurCoef > 0.0f)
        {
            blurAmp[s] += c.blurCoef * (tgt - blurAmp[s]);
            if (blurAmp[s] < 1e-9f) blurAmp[s] = 0.0f;
            tgt = blurAmp[s];
        }
        else
            blurAmp[s] = tgt;

        if (amp[s] == 0.0f && tgt > 0.0f)
        {
            // Birth: start on the measured phase so that partials line up as in the original.
            const int fc = (fa + 1 < F && cm.a (fa + 1, s) > 0.0f) ? fa + 1 : fa;
            double phi = cm.ph (fc, s);
            if (c.samplesPerFrame > 0.0)
                phi -= w * (fc - ps) * c.samplesPerFrame;
            re[s] = (float) std::cos (phi);
            im[s] = (float) std::sin (phi);
        }
        tab.get (w, ci[s], cr[s]);
        damp[s] = (tgt - amp[s]) * invNum;
        if (tgt > 0.0f) newActive = s + 1;
    }

    kernel (re, im, cr, ci, amp, damp, K8, num, out);

    // Land exactly on the targets (avoids drift) and clear ramps.
    for (int s = 0; s < K8; ++s)
    {
        amp[s] = s < K ? std::max (0.0f, amp[s] + damp[s] * (float) num) : 0.0f;
        if (amp[s] < 1e-9f) amp[s] = 0.0f;
        damp[s] = 0.0f;
    }
    active = newActive;
}

// =================================================================== Voice
void Voice::prepare (double rate, int maxSlots)
{
    outRate = rate;
    for (auto& b : sines) b.prepare (maxSlots);
    noise.prepare (rate);
    env.setSampleRate (rate);
    active = false;
}

void Voice::start (const Model* a, const Model* b, int n, float velocity, const VoiceSettings& s,
                   double glideFromSemis, uint64_t ord, uint32_t seed)
{
    A = a; B = b;
    note = n;
    order = ord;
    active = (A != nullptr);
    released = killed = false;
    killGain = 1.0f;
    velGain = (1.0f - s.velSens) + s.velSens * velocity * velocity;
    for (auto& bank : sines) bank.reset();
    noise.reset (seed);
    targetSemis = n;
    glideSemis = (s.glideMs > 0.0f && glideFromSemis >= 0.0) ? glideFromSemis : (double) n;
    t = A != nullptr ? std::clamp ((double) s.posStart, 0.0, 1.0) * A->lengthSeconds() : 0.0;
    transientPos = (A != nullptr && t * A->sampleRate < A->transientLength) ? t * A->sampleRate : -1.0;
    env.setParameters ({ s.attack, s.decay, s.sustain, s.release });
    env.reset();
    env.noteOn();
}

void Voice::release() noexcept
{
    if (! released) { released = true; env.noteOff(); }
}

void Voice::kill() noexcept
{
    killed = true;
    killStep = (float) (1.0 / (0.005 * outRate));
}

void Voice::render (float* L, float* R, int num, const VoiceSettings& s) noexcept
{
    int done = 0;
    while (active && done < num)
    {
        const int n = std::min (num - done, SineBank::maxBlock);
        renderChunk (L + done, R + done, n, s);
        done += n;
    }
}

void Voice::renderChunk (float* L, float* R, int num, const VoiceSettings& s) noexcept
{
    const Model& m = *A;
    env.setParameters ({ s.attack, s.decay, s.sustain, s.release });

    // ---- pitch (glide in semitones, constant time)
    if (glideSemis != targetSemis)
    {
        const double step = s.glideMs > 0.0f ? num / (s.glideMs * 0.001 * outRate) * 12.0 : 1e9;
        glideSemis = glideSemis < targetSemis ? std::min (targetSemis, glideSemis + step)
                                              : std::max (targetSemis, glideSemis - step);
    }
    const double rootMidi = s.rootOverride > 0 ? (double) s.rootOverride : hzToMidi (m.f0);
    const double noteFreq = m.f0 * std::pow (2.0, (glideSemis + s.bendSemis - rootMidi) / 12.0);
    const double pitchRatio = noteFreq / m.f0;

    // ---- time
    const double length = m.lengthSeconds();
    const double sps = s.freeze ? 0.0 : (double) s.speed / outRate;   // model seconds per output sample
    const double tStart = t;
    const double tEnd = t + sps * num;
    const double endTime = length + 0.5 * m.N / m.sampleRate;
    if (! s.loop && tStart >= endTime)
    {
        active = false;
        return;
    }

    const int chans = m.numChannels;
    for (int c = 0; c < chans; ++c) std::fill (tmp[c], tmp[c] + num, 0.0f);

    // ---- sines
    SineBank::Ctx ctx;
    ctx.posStart = m.timeToFrame (tStart);
    ctx.posEnd = m.timeToFrame (tEnd);
    ctx.noteFreq = noteFreq;
    ctx.outRate = outRate;
    ctx.samplesPerFrame = sps > 0.0 ? (m.hop / m.sampleRate) / sps : 0.0;
    ctx.partialLimit = s.partialLimit;
    ctx.gain = s.harmGain;
    ctx.inharmB = 0.003f * s.inharm * std::abs (s.inharm);
    ctx.blurCoef = s.blurMs > 0.0f ? (float) (1.0 - std::exp (-num / (s.blurMs * 0.001 * outRate))) : 0.0f;
    ctx.formantGain = nullptr;
    for (int c = 0; c < chans; ++c)
        sines[c].render (m, m.ch[c], ctx, tmp[c], num);

    // ---- transient + noise crossfade
    float noiseMul = 1.0f;
    if (transientPos >= 0.0)
    {
        const double step = m.sampleRate / outRate * std::clamp (pitchRatio, 0.5, 2.0);
        const int len = m.transientLength, fade = std::max (1, m.transientFade);
        auto ramp = [&] (double p) { return (float) std::clamp ((p - (len - fade)) / fade, 0.0, 1.0); };
        noiseMul = 1.0f - s.transient * (1.0f - ramp (transientPos));
        double p = transientPos;
        for (int i = 0; i < num && p < len - 1; ++i, p += step)
        {
            const int i0 = (int) p;
            const float fr = (float) (p - i0);
            const float g = s.transient * (1.0f - ramp (p));
            for (int c = 0; c < chans; ++c)
            {
                const auto& tr = m.ch[c].transient;
                tmp[c][i] += g * (tr[(size_t) i0] + fr * (tr[(size_t) i0 + 1] - tr[(size_t) i0]));
            }
        }
        transientPos = p >= len - 1 ? -1.0 : p;
    }

    // Unpitched sounds (shakers, noise): the noise layer is the main sound, so it always transposes.
    const bool noiseFollows = s.noiseFollowsPitch || ! m.pitched;
    NoiseBank::Ctx nctx { tStart, sps, noiseFollows ? pitchRatio : 1.0, s.noiseGain * noiseMul };
    noise.render (m, nctx, tmp[0], chans > 1 ? tmp[1] : nullptr, num);

    // ---- envelope, velocity, voice-steal fade
    const float* srcR = chans > 1 ? tmp[1] : tmp[0];
    for (int i = 0; i < num; ++i)
    {
        float g = env.getNextSample() * velGain;
        if (killed)
        {
            killGain -= killStep;
            if (killGain <= 0.0f) { killGain = 0.0f; active = false; }
            g *= killGain;
        }
        L[i] += g * tmp[0][i];
        R[i] += g * srcR[i];
    }
    if (! env.isActive()) active = false;

    t = tEnd;
}

// =================================================================== offline
juce::AudioBuffer<float> renderNote (const Model& m, double outRate, int numSamples, double semitones,
                                     VoiceSettings s, uint32_t seed)
{
    juce::AudioBuffer<float> out (2, numSamples);
    out.clear();
    Voice v;
    v.prepare (outRate, m.maxSlots());
    s.outRate = outRate;
    s.attack = 0.0f; s.sustain = 1.0f;
    s.velSens = 0.0f;
    const double root = hzToMidi (m.f0);
    s.rootOverride = 0;
    // Play the exact detected pitch (+ transposition) by bending from the nearest key.
    const int key = (int) std::lround (root + semitones);
    s.bendSemis = (float) (root + semitones - key);
    v.start (&m, nullptr, key, 1.0f, s, -1.0, 1, seed);
    const int block = 256;
    for (int i = 0; i < numSamples; i += block)
        v.render (out.getWritePointer (0, i), out.getWritePointer (1, i), std::min (block, numSamples - i), s);
    return out;
}
}
