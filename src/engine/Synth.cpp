#include "Synth.h"
#include "Pitch.h"
#include "SineKernel.h"
#include "FastMath.h"
#include <algorithm>
#include <cmath>

namespace recast
{
namespace
{
constexpr double twoPi = 6.283185307179586476925286766559;
constexpr double pi    = 3.1415926535897932384626433832795;
constexpr double wNyq  = twoPi * 0.45;   // partials above 0.45 x sample rate are dropped

/** Interpolation of two frequency ratios (either may be missing = 0). Partners are close in
    frequency (loop) or the same harmonic (morph), so linear is indistinguishable from log here. */
inline double blendRatio (double a, double b, double x) noexcept
{
    if (a <= 0.0) return b;
    if (b <= 0.0) return a;
    return a + (b - a) * x;
}

struct FramePos
{
    int fe = 0, fm = 0, fa = 0;   // frame at block end, at block middle (segment), at block start
    float frac = 0;               // interpolation at block end
    double ps = 0;                // clamped position at block start
};

inline FramePos framePos (double posStart, double posEnd, int F) noexcept
{
    FramePos p;
    const double lastF = (double) (F - 1);
    const double pe = std::clamp (posEnd, 0.0, lastF);
    p.fe = std::min ((int) pe, F - 2);
    p.frac = (float) (pe - p.fe);
    p.fm = std::min ((int) std::clamp (0.5 * (posStart + posEnd), 0.0, lastF), F - 1);
    p.ps = std::clamp (posStart, 0.0, lastF);
    p.fa = std::min ((int) p.ps, F - 1);
    return p;
}

inline float ampAt (const ChannelModel& cm, const FramePos& p, int s) noexcept
{
    const float a0 = cm.a (p.fe, s), a1 = cm.a (p.fe + 1, s);
    return a0 + (a1 - a0) * p.frac;
}

inline int activeAround (const ChannelModel& cm, const FramePos& p) noexcept
{
    return (int) std::max ({ cm.activeEnd[(size_t) p.fm], cm.activeEnd[(size_t) p.fe], cm.activeEnd[(size_t) p.fa] });
}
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
    S = (std::min (maxSlots, 512) + 7) & ~7;
    capacity = 3 * S;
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
    activeA = activeB = activeX = 0;
}

float SineBank::slotTarget (int idx, float tgt, double ratio, double f0, const ChannelModel& envModel, int envFrame,
                            const Ctx& c, double& wOut) noexcept
{
    wOut = -1.0;
    if (ratio > 0.0)
    {
        double stretch = 1.0;
        if (c.inharmB != 0.0f)
            stretch = std::sqrt (std::max (0.25, 1.0 + (double) c.inharmB * ratio * ratio));
        const double fs = ratio * c.noteFreq * stretch;   // sounding frequency
        wOut = twoPi * fs / c.outRate;
        if (wOut >= wNyq)
        {
            tgt = 0.0f;
            wOut = std::min (wOut, pi);
        }
        else if (tgt > 0.0f)
        {
            tgt *= c.gain;
            if (c.formantOn && ! envModel.formant.empty())
            {
                // Read the envelope at the shifted frequency relative to where the partial was.
                const float lfo = fast::log2 ((float) (ratio * f0));
                float lfe = lfo - c.log2FormantFactor;
                if (c.formantKeep) lfe += c.log2PitchRatio + (stretch != 1.0 ? fast::log2 ((float) stretch) : 0.0f);
                const float db = std::clamp (envModel.envelopeDbLog2 (envFrame, lfe) - envModel.envelopeDbLog2 (envFrame, lfo), -40.0f, 24.0f);
                tgt *= fast::exp2 (db * 0.16609640f);   // 10^(dB/20)
            }
        }
    }
    else
        tgt = 0.0f;

    if (c.blurCoef > 0.0f)
    {
        blurAmp[idx] += c.blurCoef * (tgt - blurAmp[idx]);
        if (blurAmp[idx] < 1e-9f) blurAmp[idx] = 0.0f;
        tgt = blurAmp[idx];
    }
    else
        blurAmp[idx] = tgt;
    return tgt;
}

void SineBank::startPhase (int idx, const ChannelModel& cm, int F, int fa, double ps, double w, int slot, double spf) noexcept
{
    // Start on the measured phase so that partials line up as in the original.
    const int fc = (fa + 1 < F && cm.a (fa + 1, slot) > 0.0f) ? fa + 1 : fa;
    double phi = cm.ph (fc, slot);
    if (spf > 0.0 && w > 0.0)
        phi -= w * (fc - ps) * spf;
    re[idx] = (float) std::cos (phi);
    im[idx] = (float) std::sin (phi);
}

void SineBank::finishRegion (int base, int K, int num, int& activeOut) noexcept
{
    const int K8 = (K + 7) & ~7;
    int hi = 0;
    for (int s = 0; s < K8; ++s)
    {
        float& a = amp[base + s];
        a = s < K ? std::max (0.0f, a + damp[base + s] * (float) num) : 0.0f;
        if (a < 1e-9f) a = 0.0f;
        damp[base + s] = 0.0f;
        if (a > 0.0f) hi = s + 1;
    }
    activeOut = hi;
}

void SineBank::render (const Model& mA, const ChannelModel& cm, const Ctx& c, float* out, int num) noexcept
{
    const int F = cm.numFrames;
    const int Sa = std::min (cm.numSlots, S);
    if (F < 2 || Sa == 0 || num <= 0 || capacity == 0) return;

    const auto& tab = SinCosTable::instance();
    const float invNum = 1.0f / (float) num;
    const FramePos pA = framePos (c.posStart, c.posEnd, F);
    const int limit = std::clamp (c.partialLimit, 0, Sa);

    // ---- loop-start side (same model) during a loop crossfade
    const bool xf = c.xfade > 0.0f && c.loopMatch != nullptr;
    const float x = xf ? c.xfade : 0.0f;
    FramePos pL;
    if (xf) pL = framePos (c.loopPosStart, c.loopPosEnd, F);

    // ---- morph target
    const ChannelModel* cb = c.chB;
    const bool morphing = cb != nullptr && cb->numFrames >= 2 && (c.morph > 0.0f || activeB > 0);
    if (cb == nullptr) activeB = 0;
    const float mo = morphing ? c.morph : 0.0f;
    FramePos pB;
    int Sb = 0;
    const bool harmonicMatch = morphing && mA.pitched && c.modelB != nullptr && c.modelB->pitched;
    if (morphing)
    {
        Sb = std::min (cb->numSlots, S);
        pB = framePos (c.posB, c.posB, cb->numFrames);
    }
    if (harmonicMatch)
    {
        // Best (loudest) slot per harmonic number, in A and in B.
        std::fill (std::begin (harmA), std::end (harmA), (int16_t) -1);
        std::fill (std::begin (harmB), std::end (harmB), (int16_t) -1);
        auto build = [] (const ChannelModel& m, const FramePos& p, int n, int16_t* map)
        {
            for (int s = 0; s < n; ++s)
            {
                const float a = ampAt (m, p, s), r = m.r (p.fm, s);
                if (a <= 0.0f || r <= 0.0f) continue;
                const int h = (int) (r + 0.5f);
                if (h < 1 || h >= 512 || std::abs (r - h) > 0.25f) continue;
                if (map[h] < 0 || ampAt (m, p, map[h]) < a) map[h] = (int16_t) s;
            }
        };
        build (cm, pA, std::min (Sa, std::max (activeAround (cm, pA), activeA)), harmA);
        build (*cb, pB, std::min (Sb, std::max (activeAround (*cb, pB), activeB)), harmB);
    }

    // ================= region A: model A's slots
    const int needA = std::min (limit, activeAround (cm, pA));
    const int KA = std::min (Sa, std::max (needA, activeA));
    for (int s = 0; s < KA; ++s)
    {
        float tgt = s < limit ? ampAt (cm, pA, s) : 0.0f;
        double ratio = cm.r (pA.fm, s);
        if (xf)
        {
            const int m = c.loopMatch[s];
            if (m >= 0 && m < Sa)
            {
                tgt = (1.0f - x) * tgt + x * (m < limit ? ampAt (cm, pL, m) : 0.0f);
                ratio = blendRatio (ratio, cm.r (pL.fm, m), x);
            }
            else
                tgt *= 1.0f - x;
        }
        if (morphing)
        {
            bool matched = false;
            if (harmonicMatch && ratio > 0.0)
            {
                const int h = (int) (ratio + 0.5);
                if (h >= 1 && h < 512 && std::abs (ratio - h) <= 0.25 && harmA[h] == s && harmB[h] >= 0)
                {
                    const int b = harmB[h];
                    tgt = (1.0f - mo) * tgt + mo * ampAt (*cb, pB, b);
                    ratio = blendRatio (ratio, cb->r (pB.fm, b) * c.ratioScaleB, mo);
                    matched = true;
                }
            }
            if (! matched) tgt *= 1.0f - mo;
        }
        double w;
        tgt = slotTarget (s, tgt, ratio, mA.f0, cm, pA.fe, c, w);
        if (amp[s] == 0.0f && tgt > 0.0f)
            startPhase (s, cm, F, pA.fa, pA.ps, w, s, c.samplesPerFrame);
        if (w >= 0.0) tab.get (w, ci[s], cr[s]);
        damp[s] = (tgt - amp[s]) * invNum;
    }

    // ================= region B: morph target's own slots (unmatched partials fade in)
    int KB = 0;
    if (morphing)
    {
        const int limitB = std::clamp (c.partialLimit, 0, Sb);
        const int needB = c.morph > 0.0f ? std::min (limitB, activeAround (*cb, pB)) : 0;
        KB = std::min (Sb, std::max (needB, activeB));
        for (int b = 0; b < KB; ++b)
        {
            const int idx = S + b;
            float tgt = b < limitB ? ampAt (*cb, pB, b) : 0.0f;
            const double ratio = cb->r (pB.fm, b) * c.ratioScaleB;
            bool matched = false;
            if (harmonicMatch && ratio > 0.0)
            {
                const int h = (int) (ratio + 0.5);
                matched = h >= 1 && h < 512 && std::abs (ratio - h) <= 0.25 && harmB[h] == b && harmA[h] >= 0;
            }
            tgt = matched ? 0.0f : tgt * mo;
            double w;
            tgt = slotTarget (idx, tgt, ratio, c.modelB->f0 / c.ratioScaleB, *cb, pB.fe, c, w);
            if (amp[idx] == 0.0f && tgt > 0.0f)
                startPhase (idx, *cb, cb->numFrames, pB.fa, pB.ps, w, b, 0.0);
            if (w >= 0.0) tab.get (w, ci[idx], cr[idx]);
            damp[idx] = (tgt - amp[idx]) * invNum;
        }
    }

    // ================= region X: loop-start partials that have no partner at the loop end
    int KX = 0;
    if (xf || activeX > 0)
    {
        const int needX = xf ? std::min (limit, activeAround (cm, pL)) : 0;
        KX = std::min (Sa, std::max (needX, activeX));
        for (int b = 0; b < KX; ++b)
        {
            const int idx = 2 * S + b;
            float tgt = 0.0f;
            double ratio = 0.0;
            if (xf)
            {
                ratio = cm.r (pL.fm, b);
                if (c.loopRev[b] < 0 && b < limit) tgt = x * ampAt (cm, pL, b);
            }
            else
                ratio = cm.r (pA.fm, b);
            double w;
            tgt = slotTarget (idx, tgt, ratio, mA.f0, cm, xf ? pL.fe : pA.fe, c, w);
            if (amp[idx] == 0.0f && tgt > 0.0f)
                startPhase (idx, cm, F, pL.fa, pL.ps, w, b, c.samplesPerFrame);
            if (w >= 0.0) tab.get (w, ci[idx], cr[idx]);
            damp[idx] = (tgt - amp[idx]) * invNum;
        }
    }

    // ================= oscillators
    if (KA > 0) kernel (re, im, cr, ci, amp, damp, (KA + 7) & ~7, num, out);
    if (KB > 0) kernel (re + S, im + S, cr + S, ci + S, amp + S, damp + S, (KB + 7) & ~7, num, out);
    if (KX > 0) kernel (re + 2 * S, im + 2 * S, cr + 2 * S, ci + 2 * S, amp + 2 * S, damp + 2 * S, (KX + 7) & ~7, num, out);

    finishRegion (0, KA, num, activeA);
    if (morphing) finishRegion (S, KB, num, activeB);
    if (KX > 0) finishRegion (2 * S, KX, num, activeX);
}

void SineBank::loopWrap (const int16_t* rev, int numSlots) noexcept
{
    const int n = std::min (numSlots, S);
    float* xr = re + 2 * S; float* xi = im + 2 * S; float* xa = amp + 2 * S;
    float* xc = cr + 2 * S; float* xs = ci + 2 * S; float* xb = blurAmp + 2 * S;
    // New state for slot b: from the A oscillator that carried its partial, or from its X oscillator.
    alignas (32) float tmpRe[512], tmpIm[512], tmpAmp[512], tmpCr[512], tmpCi[512], tmpBlur[512];
    for (int b = 0; b < n; ++b)
    {
        const int src = rev[b];
        if (src >= 0 && src < n)
        {
            tmpRe[b] = re[src]; tmpIm[b] = im[src]; tmpAmp[b] = amp[src];
            tmpCr[b] = cr[src]; tmpCi[b] = ci[src]; tmpBlur[b] = blurAmp[src];
        }
        else
        {
            tmpRe[b] = xr[b]; tmpIm[b] = xi[b]; tmpAmp[b] = xa[b];
            tmpCr[b] = xc[b]; tmpCi[b] = xs[b]; tmpBlur[b] = xb[b];
        }
    }
    int hi = 0;
    for (int b = 0; b < S; ++b)
    {
        if (b < n)
        {
            re[b] = tmpRe[b]; im[b] = tmpIm[b]; amp[b] = tmpAmp[b];
            cr[b] = tmpCr[b]; ci[b] = tmpCi[b]; blurAmp[b] = tmpBlur[b];
        }
        else
            amp[b] = blurAmp[b] = 0.0f;
        if (amp[b] > 0.0f) hi = b + 1;
        xa[b] = xb[b] = 0.0f;
    }
    activeA = hi;
    activeX = 0;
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
    matchedEnd = matchedStart = -1;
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

void Voice::buildLoopMatch (int c, int fEnd, int fStart, double tol) noexcept
{
    const ChannelModel& cm = A->ch[c];
    const int S = std::min (cm.numSlots, 512);
    std::fill (loopMatch[c], loopMatch[c] + 512, (int16_t) -1);
    std::fill (loopRev[c], loopRev[c] + 512, (int16_t) -1);
    int16_t ai[512], bi[512];
    int na = 0, nb = 0;
    for (int s = 0; s < S; ++s)
    {
        if (cm.a (fEnd, s) > 0.0f && cm.r (fEnd, s) > 0.0f) ai[na++] = (int16_t) s;
        if (cm.a (fStart, s) > 0.0f && cm.r (fStart, s) > 0.0f) bi[nb++] = (int16_t) s;
    }
    std::sort (bi, bi + nb, [&] (int16_t x, int16_t y) { return cm.r (fStart, x) < cm.r (fStart, y); });
    std::sort (ai, ai + na, [&] (int16_t x, int16_t y) { return cm.a (fEnd, x) > cm.a (fEnd, y); });
    for (int i = 0; i < na; ++i)
    {
        const int a = ai[i];
        const double ra = cm.r (fEnd, a);
        const double maxD = A->pitched ? std::min (tol, 0.03 * ra + 0.05) : 0.03 * ra;
        // binary search for the nearest ratio, then look outwards for the closest unused one
        int lo = 0, hi = nb;
        while (lo < hi) { const int mid = (lo + hi) / 2; if (cm.r (fStart, bi[mid]) < ra) lo = mid + 1; else hi = mid; }
        int best = -1;
        double bestD = maxD;
        for (int j = lo - 1; j >= 0; --j)
        {
            const double d = ra - cm.r (fStart, bi[j]);
            if (d > bestD) break;
            if (loopRev[c][bi[j]] < 0) { best = bi[j]; bestD = d; break; }
        }
        for (int j = lo; j < nb; ++j)
        {
            const double d = cm.r (fStart, bi[j]) - ra;
            if (d > bestD) break;
            if (loopRev[c][bi[j]] < 0) { best = bi[j]; bestD = d; break; }
        }
        if (best >= 0) { loopMatch[c][a] = (int16_t) best; loopRev[c][best] = (int16_t) a; }
    }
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

    // ---- loop region (seconds in A)
    const double length = m.lengthSeconds();
    const double minLoop = 4.0 * m.hop / m.sampleRate;
    double ls = std::clamp ((double) s.loopStart, 0.0, 1.0) * length;
    double le = std::clamp ((double) s.loopEnd, 0.0, 1.0) * length;
    if (le < ls) std::swap (ls, le);
    const bool loopOn = s.loop && (le - ls) >= minLoop;
    const double loopLen = le - ls;
    // Crossfade before the wrap; at least 10 ms (even at X-Fade 0 %) so the wrap never ticks.
    const double fadeLen = loopOn ? std::min (std::max ((double) std::clamp (s.loopFade, 0.0f, 1.0f) * loopLen,
                                                        std::min (0.01, 0.5 * loopLen)), ls) : 0.0;

    const int chans = m.numChannels;
    if (loopOn)
    {
        const int F = m.ch[0].numFrames;
        const int fE = std::clamp ((int) std::lround (m.timeToFrame (le)), 0, F - 1);
        const int fS = std::clamp ((int) std::lround (m.timeToFrame (ls)), 0, F - 1);
        if (fE != matchedEnd || fS != matchedStart)
        {
            for (int c = 0; c < chans; ++c) buildLoopMatch (c, fE, fS, 0.35);
            matchedEnd = fE; matchedStart = fS;
        }
        if (t >= le)
        {
            t -= loopLen;
            if (t >= le || t < ls) t = ls;
            for (int c = 0; c < chans; ++c) sines[c].loopWrap (loopRev[c], m.ch[c].numSlots);
        }
    }

    // ---- time
    const double sps = s.freeze ? 0.0 : (double) s.speed / outRate;   // model seconds per output sample
    const double tStart = t;
    const double tEnd = t + sps * num;
    const double endTime = length + 0.5 * m.N / m.sampleRate;
    if (! loopOn && tStart >= endTime)
    {
        active = false;
        return;
    }
    float xfade = 0.0f;
    if (loopOn && fadeLen > 0.0 && tEnd > le - fadeLen)
        xfade = (float) std::clamp ((tEnd - (le - fadeLen)) / fadeLen, 0.0, 1.0);

    for (int c = 0; c < chans; ++c) std::fill (tmp[c], tmp[c] + num, 0.0f);

    // ---- morph target (follows A's position as a fraction of the length)
    const bool haveB = B != nullptr;
    const double timeScaleB = haveB ? B->lengthSeconds() / std::max (1e-6, length) : 1.0;
    const float morph = haveB ? std::clamp (s.morph, 0.0f, 1.0f) : 0.0f;

    // ---- sines
    const float formantFactor = (float) std::pow (2.0, s.formantSemis / 12.0);
    SineBank::Ctx ctx;
    ctx.posStart = m.timeToFrame (tStart);
    ctx.posEnd = m.timeToFrame (tEnd);
    ctx.samplesPerFrame = sps > 0.0 ? (m.hop / m.sampleRate) / sps : 0.0;
    ctx.xfade = xfade;
    ctx.loopPosStart = m.timeToFrame (tStart - loopLen);
    ctx.loopPosEnd = m.timeToFrame (tEnd - loopLen);
    ctx.modelB = B;
    // B plays at the same note as A: its partials are relative to its own detected pitch, moved by
    // the B root override (if set) and B tune.
    double ratioScaleB = 1.0;
    if (haveB)
    {
        const double autoRootB = hzToMidi (B->f0);
        const double rootB = s.rootOverrideB > 0 ? (double) s.rootOverrideB : autoRootB;
        ratioScaleB = std::pow (2.0, (autoRootB - rootB + s.tuneB) / 12.0);
    }
    ctx.ratioScaleB = ratioScaleB;
    ctx.morph = morph;
    if (haveB) ctx.posB = B->timeToFrame (std::min (tEnd * timeScaleB, B->lengthSeconds()));
    ctx.noteFreq = noteFreq;
    ctx.outRate = outRate;
    ctx.partialLimit = s.partialLimit;
    ctx.gain = s.harmGain;
    ctx.inharmB = 0.003f * s.inharm * std::abs (s.inharm);
    ctx.blurCoef = s.blurMs > 0.0f ? (float) (1.0 - std::exp (-num / (s.blurMs * 0.001 * outRate))) : 0.0f;
    ctx.formantFactor = formantFactor;
    ctx.log2FormantFactor = s.formantSemis / 12.0f;
    ctx.log2PitchRatio = (float) std::log2 (pitchRatio);
    ctx.formantKeep = s.formantKeep;
    ctx.formantOn = std::abs (s.formantSemis) > 0.01f || (s.formantKeep && std::abs (pitchRatio - 1.0) > 1e-3);
    for (int c = 0; c < chans; ++c)
    {
        if (loopOn) { ctx.loopMatch = loopMatch[c]; ctx.loopRev = loopRev[c]; }
        ctx.chB = haveB ? &B->ch[std::min (c, B->numChannels - 1)] : nullptr;
        sines[c].render (m, m.ch[c], ctx, tmp[c], num);
    }

    // ---- transient (A and B blended by morph) + noise crossfade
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
                float v = tr[(size_t) i0] + fr * (tr[(size_t) i0 + 1] - tr[(size_t) i0]);
                if (morph > 0.0f)
                {
                    const auto& tb = B->ch[std::min (c, B->numChannels - 1)].transient;
                    const float vb = (size_t) i0 + 1 < tb.size() ? tb[(size_t) i0] + fr * (tb[(size_t) i0 + 1] - tb[(size_t) i0]) : 0.0f;
                    v += morph * (vb - v);
                }
                tmp[c][i] += g * v;
            }
        }
        transientPos = p >= len - 1 ? -1.0 : p;
    }

    // Unpitched sounds (shakers, noise): the noise layer is the main sound, so it always transposes.
    const bool noiseFollows = s.noiseFollowsPitch || ! m.pitched;
    NoiseBank::Ctx nctx;
    nctx.timeNow = tStart;
    nctx.secondsPerSample = sps;
    nctx.freqScale = (noiseFollows ? pitchRatio : 1.0) * formantFactor;
    nctx.gain = s.noiseGain * noiseMul;
    nctx.xfade = xfade;
    nctx.loopTimeOffset = loopLen;
    nctx.modelB = B;
    nctx.morph = morph;
    nctx.timeScaleB = timeScaleB;
    nctx.freqScaleB = noiseFollows ? ratioScaleB : 1.0;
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
                                     VoiceSettings s, uint32_t seed, const Model* morphTarget)
{
    juce::AudioBuffer<float> out (2, numSamples);
    out.clear();
    Voice v;
    v.prepare (outRate, 512);
    s.outRate = outRate;
    s.attack = 0.0f; s.sustain = 1.0f;
    s.velSens = 0.0f;
    const double root = hzToMidi (m.f0);
    s.rootOverride = 0;
    // Play the exact detected pitch (+ transposition) by bending from the nearest key.
    const int key = (int) std::lround (root + semitones);
    s.bendSemis = (float) (root + semitones - key);
    v.start (&m, morphTarget, key, 1.0f, s, -1.0, 1, seed);
    const int block = 256;
    for (int i = 0; i < numSamples; i += block)
        v.render (out.getWritePointer (0, i), out.getWritePointer (1, i), std::min (block, numSamples - i), s);
    return out;
}
}
