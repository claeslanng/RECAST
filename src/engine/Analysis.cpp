#include "Analysis.h"
#include "Pitch.h"
#include "Synth.h"
#include <juce_dsp/juce_dsp.h>
#include <emmintrin.h>
#include <intrin.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace spectra
{
namespace
{
constexpr double twoPi = 6.283185307179586476925286766559;

int log2Int (int n) { int o = 0; while ((1 << o) < n) ++o; return o; }

/** Power-of-two multiplier that keeps window lengths roughly constant in seconds. */
int rateScale (double sr) { return 1 << std::max (0, (int) std::lround (std::log2 (sr / 44100.0))); }

bool cancelled (const std::atomic<bool>* c) { return c != nullptr && c->load (std::memory_order_relaxed); }

struct Track
{
    int start = 0;
    std::vector<detail::Peak> peaks;
    double energy = 0.0;
    int end() const { return start + (int) peaks.size() - 1; }
};
}

namespace detail
{
int sineWindowFor (double f0, double sr) { return (f0 < 150.0 ? 4096 : 2048) * rateScale (sr); }
int noiseFftFor (double sr)              { return 1024 * rateScale (sr); }

PeakFrames findPeaks (const float* x, int n, double sr, int N, int maxPeaks, const std::atomic<bool>* cancel, int hop)
{
    if (hop <= 0) hop = N / 4;
    const int Nfft = 2 * N, half = Nfft / 2;
    juce::dsp::FFT fft (log2Int (Nfft));

    std::vector<float> w ((size_t) N);
    double wsum = 0.0;
    for (int i = 0; i < N; ++i) { w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (twoPi * i / N)); wsum += w[(size_t) i]; }

    // Frames as in the prototype: x padded by N zeros on both sides, s = 0, hop, ... < n + N.
    const int numFrames = (n + N + hop - 1) / hop;
    auto sampleAt = [&] (int i) { i -= N; return (i >= 0 && i < n) ? x[i] : 0.0f; };

    std::vector<float> buf ((size_t) Nfft * 2);
    std::vector<float> mag ((size_t) half + 1);
    auto transform = [&] (int f)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        const int s = f * hop;
        for (int j = 0; j < N / 2; ++j)
        {
            buf[(size_t) j] = sampleAt (s + N / 2 + j) * w[(size_t) (N / 2 + j)];
            buf[(size_t) (Nfft - N / 2 + j)] = sampleAt (s + j) * w[(size_t) j];
        }
        fft.performRealOnlyForwardTransform (buf.data(), true);
        for (int k = 0; k <= half; ++k)
        {
            const double re = buf[(size_t) 2 * k], im = buf[(size_t) 2 * k + 1];
            mag[(size_t) k] = (float) (re * re + im * im);   // power; converted to dB only at peaks
        }
    };

    auto toDb = [] (double p) { return 10.0 * std::log10 (p + 1e-24); };

    // Pass 1: global maximum (dB).
    float gmax = -1000.0f;
    std::vector<float> frameMax ((size_t) numFrames);
    for (int f = 0; f < numFrames; ++f)
    {
        if (cancelled (cancel)) return {};
        transform (f);
        frameMax[(size_t) f] = (float) toDb (*std::max_element (mag.begin(), mag.end()));
        gmax = std::max (gmax, frameMax[(size_t) f]);
    }

    // Pass 2: peaks.
    PeakFrames frames ((size_t) numFrames);
    std::vector<int> ks;
    for (int f = 0; f < numFrames; ++f)
    {
        if (cancelled (cancel)) return {};
        const float fmax = frameMax[(size_t) f];
        if (fmax < gmax - 90.0f) continue;
        transform (f);
        const float thr = (float) std::pow (10.0, std::max (fmax - 80.0f, gmax - 90.0f) / 10.0);
        ks.clear();
        for (int k = 1; k < half; ++k)
            if (mag[(size_t) k] > mag[(size_t) k - 1] && mag[(size_t) k] >= mag[(size_t) k + 1] && mag[(size_t) k] > thr)
                ks.push_back (k);
        if ((int) ks.size() > maxPeaks)
        {
            std::nth_element (ks.begin(), ks.begin() + maxPeaks, ks.end(),
                              [&] (int a, int b) { return mag[(size_t) a] > mag[(size_t) b]; });
            ks.resize ((size_t) maxPeaks);
            std::sort (ks.begin(), ks.end());
        }
        auto& out = frames[(size_t) f];
        out.reserve (ks.size());
        for (int k : ks)
        {
            const double a = toDb (mag[(size_t) k - 1]), b = toDb (mag[(size_t) k]), c = toDb (mag[(size_t) k + 1]);
            const double p = 0.5 * (a - c) / (a - 2.0 * b + c + 1e-12);
            const double freq = (k + p) * sr / Nfft;
            if (freq >= sr / 2 - 50.0) continue;
            const double amp = std::pow (10.0, (b - 0.25 * (a - c) * p) / 20.0) * 2.0 / wsum;
            const double ph = std::atan2 ((double) buf[(size_t) 2 * k + 1], (double) buf[(size_t) 2 * k]);
            out.push_back ({ (float) freq, (float) amp, (float) ph });
        }
    }
    return frames;
}

std::vector<float> olaSines (const PeakFrames& frames, int n, double sr, int N, int hop)
{
    if (hop <= 0) hop = N / 4;
    std::vector<double> out ((size_t) n + 2 * (size_t) N, 0.0);
    std::vector<double> w ((size_t) N);
    double wsumv = 0.0;
    for (int i = 0; i < N; ++i) { w[(size_t) i] = 0.5 - 0.5 * std::cos (twoPi * i / N); wsumv += w[(size_t) i]; }

    // Each frame: sum of cos(w t + phi), t = -N/2 .. N/2-1, four partials at a time with SSE rotators.
    std::vector<__m128> acc ((size_t) N);
    alignas (16) float re[4], im[4], cr[4], ci[4], am[4];
    for (size_t f = 0; f < frames.size(); ++f)
    {
        const auto& P = frames[f];
        if (P.empty()) continue;
        std::fill (acc.begin(), acc.end(), _mm_setzero_ps());
        for (size_t k = 0; k < P.size(); k += 4)
        {
            for (int l = 0; l < 4; ++l)
            {
                if (k + (size_t) l < P.size())
                {
                    const auto& pk = P[k + (size_t) l];
                    const double om = twoPi * pk.freq / sr;
                    re[l] = (float) std::cos (pk.phase - om * (N / 2));
                    im[l] = (float) std::sin (pk.phase - om * (N / 2));
                    cr[l] = (float) std::cos (om); ci[l] = (float) std::sin (om);
                    am[l] = pk.amp;
                }
                else { re[l] = im[l] = ci[l] = am[l] = 0.0f; cr[l] = 1.0f; }
            }
            __m128 r = _mm_load_ps (re), i = _mm_load_ps (im);
            const __m128 vc = _mm_load_ps (cr), vs = _mm_load_ps (ci), a = _mm_load_ps (am);
            for (int j = 0; j < N; ++j)
            {
                acc[(size_t) j] = _mm_add_ps (acc[(size_t) j], _mm_mul_ps (a, r));
                const __m128 nr = _mm_sub_ps (_mm_mul_ps (r, vc), _mm_mul_ps (i, vs));
                i = _mm_add_ps (_mm_mul_ps (r, vs), _mm_mul_ps (i, vc));
                r = nr;
            }
        }
        const size_t s0 = f * (size_t) hop;
        for (int j = 0; j < N && s0 + (size_t) j < out.size(); ++j)
        {
            alignas (16) float v[4];
            _mm_store_ps (v, acc[(size_t) j]);
            out[s0 + (size_t) j] += (double) (v[0] + v[1] + v[2] + v[3]) * w[(size_t) j];
        }
    }
    const double g = 1.0 / (wsumv / hop);   // Hann overlap-add gain
    std::vector<float> res ((size_t) n);
    for (int i = 0; i < n; ++i) res[(size_t) i] = (float) (out[(size_t) (i + N)] * g);
    return res;
}

std::vector<int> noiseBandEdges (int nfft, double sr, int wanted)
{
    auto erb    = [] (double f) { return 21.4 * std::log10 (1.0 + 0.00437 * f); };
    auto erbInv = [] (double e) { return (std::pow (10.0, e / 21.4) - 1.0) / 0.00437; };
    const int nBins = nfft / 2 + 1;
    const double top = erb (sr / 2);
    std::vector<int> edges { 0 };
    for (int b = 1; b < wanted; ++b)
    {
        const int bin = (int) std::lround (erbInv (top * b / wanted) / (sr / nfft));
        if (bin > edges.back() && bin < nBins) edges.push_back (bin);
    }
    edges.push_back (nBins);
    return edges;
}
} // namespace detail

/** The oscillator bank's output for one channel at the original pitch and speed. */
std::vector<float> detail::renderSinesOriginal (const Model& m, const ChannelModel& cm, int n)
{
    SineBank bank;
    bank.prepare (cm.numSlots);
    std::vector<float> out ((size_t) n, 0.0f);
    const double spf = (double) m.hop;   // output samples per frame at speed 1
    for (int i = 0; i < n; i += SineBank::maxBlock)
    {
        const int num = std::min (SineBank::maxBlock, n - i);
        SineBank::Ctx c {};
        c.posStart = (i + m.N * 0.5) / m.hop;
        c.posEnd = (i + num + m.N * 0.5) / m.hop;
        c.noteFreq = m.f0;
        c.outRate = m.sampleRate;
        c.samplesPerFrame = spf;
        c.partialLimit = cm.numSlots;
        c.gain = 1.0f;
        bank.render (m, cm, c, out.data() + i, num);
    }
    return out;
}

// ===================================================================================
std::unique_ptr<Model> analyse (const float* const* channels, int numChannels, int n, double sr,
                                const AnalysisOptions& opt, const std::atomic<bool>* cancel)
{
    using namespace detail;
    static const bool profile = juce::SystemStats::getEnvironmentVariable ("SPECTRA_PROFILE", {}).isNotEmpty();
    double profT = juce::Time::getMillisecondCounterHiRes();
    #define PROF(label) if (profile) { const double nowT = juce::Time::getMillisecondCounterHiRes(); std::fprintf (stderr, "  [%s %.0f ms]", label, nowT - profT); profT = nowT; }
    auto m = std::make_unique<Model>();
    m->sampleRate = sr;
    m->numSamples = n;
    m->numChannels = std::clamp (numChannels, 1, 2);

    // ---- 1. Pitch
    if (opt.forcedF0 > 0.0)
    {
        m->f0 = opt.forcedF0;
        m->pitched = true;
    }
    else
    {
        const int ch = louderChannel (channels, m->numChannels, n);
        const auto pr = detectPitch (channels[ch], n, sr);
        m->f0 = pr.f0;
        m->pitched = pr.pitched;
    }

    m->N = sineWindowFor (m->f0, sr);
    m->hop = m->N / std::max (2, opt.hopDivisor);
    m->noiseN = noiseFftFor (sr);
    m->noiseHop = m->noiseN / 4;

    const auto edges = noiseBandEdges (m->noiseN, sr, opt.noiseBands);
    m->numBands = (int) edges.size() - 1;
    m->bandCentreHz.resize ((size_t) m->numBands);
    for (int b = 0; b < m->numBands; ++b)
        m->bandCentreHz[(size_t) b] = (float) (0.5 * (edges[(size_t) b] + edges[(size_t) b + 1] - 1) * sr / m->noiseN);

    const double dt = (double) m->hop / sr;
    std::vector<std::vector<float>> residuals ((size_t) m->numChannels), oscSines ((size_t) m->numChannels);

    auto analyseChannel = [&] (int c) -> bool
    {
        const float* x = channels[c];
        auto& cm = m->ch[c];

        // ---- 2. Peaks
        PeakFrames peaks = findPeaks (x, n, sr, m->N, opt.maxPeaks, cancel, m->hop);
        if (cancelled (cancel)) return false;
        const int F = (int) peaks.size();

        // ---- 3. Partial tracking: greedy nearest-frequency matching with births and deaths.
        std::vector<Track> tracks;
        std::vector<int> alive;   // indices into tracks, alive at the previous frame
        struct Cand { float df; int t, p; };
        std::vector<Cand> cands;
        std::vector<char> peakUsed;
        auto tolerance = [&] (double f)
        {
            const double t = std::max (opt.trackTolRel * f, opt.trackTolHz * m->hop / 512.0);
            return m->pitched ? std::min (t, 0.45 * m->f0) : std::min (t, 60.0);
        };
        for (int f = 0; f < F; ++f)
        {
            const auto& P = peaks[(size_t) f];
            cands.clear();
            for (int ti : alive)
            {
                const double tf = tracks[(size_t) ti].peaks.back().freq;
                const double tol = tolerance (tf);
                auto lo = std::lower_bound (P.begin(), P.end(), tf - tol, [] (const Peak& pk, double v) { return pk.freq < v; });
                const double ta = tracks[(size_t) ti].peaks.back().amp;
                for (auto it = lo; it != P.end() && it->freq <= tf + tol; ++it)
                {
                    const double ddb = std::abs (20.0 * std::log10 ((it->amp + 1e-12) / (ta + 1e-12)));
                    cands.push_back ({ (float) (std::abs (it->freq - tf) / tol + ddb * opt.trackAmpWeight), ti, (int) (it - P.begin()) });
                }
            }
            std::sort (cands.begin(), cands.end(), [] (const Cand& a, const Cand& b) { return a.df < b.df; });
            peakUsed.assign (P.size(), 0);
            std::vector<int> next;
            next.reserve (P.size());
            std::vector<char> trackDone (tracks.size(), 0);
            for (const auto& cd : cands)
            {
                if (peakUsed[(size_t) cd.p] || trackDone[(size_t) cd.t]) continue;
                peakUsed[(size_t) cd.p] = 1;
                trackDone[(size_t) cd.t] = 1;
                tracks[(size_t) cd.t].peaks.push_back (P[(size_t) cd.p]);
                next.push_back (cd.t);
            }
            for (size_t pi = 0; pi < P.size(); ++pi)
            {
                if (peakUsed[pi]) continue;
                Track t;
                t.start = f;
                t.peaks.push_back (P[pi]);
                next.push_back ((int) tracks.size());
                tracks.push_back (std::move (t));
            }
            alive.swap (next);
        }
        for (auto& t : tracks)
            for (const auto& pk : t.peaks) t.energy += (double) pk.amp * pk.amp;

        // ---- 4. Slot assignment, most important tracks first, lowest free slot.
        std::vector<int> order (tracks.size());
        std::iota (order.begin(), order.end(), 0);
        std::sort (order.begin(), order.end(), [&] (int a, int b) { return tracks[(size_t) a].energy > tracks[(size_t) b].energy; });
        // Occupancy as one 512-bit set per frame: a track fits a slot if the slot is free from one
        // frame before its birth to one frame after its death.
        constexpr int words = 8;
        const int maxSlots = std::min (opt.maxSlots, words * 64);
        std::vector<std::array<uint64_t, words>> occ ((size_t) F);
        for (auto& o : occ) o.fill (0);
        std::vector<int> slotOf (tracks.size(), -1);
        int usedSlots = 0;
        for (int ti : order)
        {
            const auto& t = tracks[(size_t) ti];
            const int lo = std::max (0, t.start - 1), hi = std::min (F - 1, t.end() + 1);
            std::array<uint64_t, words> busy {};
            for (int f = lo; f <= hi; ++f)
                for (int w = 0; w < words; ++w) busy[(size_t) w] |= occ[(size_t) f][(size_t) w];
            int slot = -1;
            for (int w = 0; w < words && slot < 0; ++w)
                if (~busy[(size_t) w] != 0)
                {
                    unsigned long bit;
                    _BitScanForward64 (&bit, ~busy[(size_t) w]);
                    slot = w * 64 + (int) bit;
                }
            if (slot < 0 || slot >= maxSlots) continue;   // dropped: becomes part of the residual
            for (int f = t.start; f <= t.end(); ++f) occ[(size_t) f][(size_t) (slot >> 6)] |= 1ull << (slot & 63);
            slotOf[(size_t) ti] = slot;
            usedSlots = std::max (usedSlots, slot + 1);
        }

        const int S = std::max (1, usedSlots);
        cm.numFrames = F;
        cm.numSlots = S;
        cm.amp.assign ((size_t) F * S, 0.0f);
        cm.ratio.assign ((size_t) F * S, 0.0f);
        cm.phase.assign ((size_t) F * S, 0.0f);
        std::vector<float> freq ((size_t) F * S, 0.0f);
        PeakFrames kept ((size_t) F);
        for (size_t ti = 0; ti < tracks.size(); ++ti)
        {
            const int s = slotOf[ti];
            if (s < 0) continue;
            const auto& t = tracks[ti];
            for (size_t i = 0; i < t.peaks.size(); ++i)
            {
                const size_t idx = (size_t) (t.start + (int) i) * S + s;
                cm.amp[idx] = t.peaks[i].amp;
                cm.phase[idx] = t.peaks[i].phase;
                freq[idx] = t.peaks[i].freq;
                kept[(size_t) t.start + i].push_back (t.peaks[i]);
            }
        }

        // ---- 5. Per-segment frequency. Where a partial is alive at both ends, derive it from the
        //         unwrapped phase advance so the oscillator lands exactly on the measured phase.
        for (int f = 0; f < F; ++f)
            for (int s = 0; s < S; ++s)
            {
                const size_t i0 = (size_t) f * S + s;
                const bool a0 = cm.amp[i0] > 0.0f;
                const bool a1 = f + 1 < F && cm.amp[i0 + S] > 0.0f;
                double fr = 0.0;
                if (a0 && a1)
                {
                    const double f0s = freq[i0], f1s = freq[i0 + S];
                    const double pred = twoPi * 0.5 * (f0s + f1s) * dt;
                    const double dphi = (double) cm.phase[i0 + S] - cm.phase[i0];
                    const double adv = dphi + twoPi * std::round ((pred - dphi) / twoPi);
                    fr = adv / (twoPi * dt);
                    if (fr <= 0.0) fr = 0.5 * (f0s + f1s);
                }
                else if (a0) fr = freq[i0];
                else if (a1) fr = freq[i0 + S];
                cm.ratio[i0] = (float) (fr / m->f0);
            }

        // ---- 5b. Spectral envelope per frame for formant processing: a piecewise-linear line
        //          (dB over log frequency) through the partials that are local maxima within half a
        //          harmonic spacing, so it follows the formant envPeaks without dipping between harmonics.
        {
            const int E = ChannelModel::formantPoints;
            const double lo = std::log2 ((double) ChannelModel::formantMinHz);
            const double step = (std::log2 ((double) ChannelModel::formantMaxHz) - lo) / (E - 1);
            cm.formant.assign ((size_t) F * E, -120.0f);
            std::vector<std::pair<float, float>> pts, envPeaks;   // (freq Hz, dB)
            for (int f = 0; f < F; ++f)
            {
                pts.clear(); envPeaks.clear();
                for (int s = 0; s < S; ++s)
                {
                    const size_t idx = (size_t) f * S + s;
                    if (cm.amp[idx] > 0.0f) pts.push_back ({ freq[idx], (float) (20.0 * std::log10 ((double) cm.amp[idx])) });
                }
                if (pts.empty()) continue;
                std::sort (pts.begin(), pts.end());
                for (size_t i = 0; i < pts.size(); ++i)
                {
                    const float reach = m->pitched ? 0.5f * (float) m->f0 : 0.1f * pts[i].first;
                    bool isMax = true;
                    for (size_t j = i; j-- > 0 && pts[i].first - pts[j].first < reach && isMax;) isMax = pts[j].second <= pts[i].second;
                    for (size_t j = i + 1; j < pts.size() && pts[j].first - pts[i].first < reach && isMax; ++j) isMax = pts[j].second < pts[i].second;
                    if (isMax) envPeaks.push_back (pts[i]);
                }
                float* row = cm.formant.data() + (size_t) f * E;
                size_t k = 0;
                for (int e = 0; e < E; ++e)
                {
                    const double g = std::pow (2.0, lo + e * step);
                    while (k + 1 < envPeaks.size() && envPeaks[k + 1].first < g) ++k;
                    if (g <= envPeaks.front().first)     row[e] = envPeaks.front().second;
                    else if (k + 1 >= envPeaks.size())   row[e] = envPeaks.back().second;
                    else
                    {
                        const double x0 = std::log2 ((double) envPeaks[k].first), x1 = std::log2 ((double) envPeaks[k + 1].first);
                        const double t = std::clamp ((std::log2 (g) - x0) / std::max (1e-9, x1 - x0), 0.0, 1.0);
                        row[e] = (float) (envPeaks[k].second + t * (envPeaks[k + 1].second - envPeaks[k].second));
                    }
                }
            }
        }

        cm.activeEnd.assign ((size_t) F, 0);
        for (int f = 0; f < F; ++f)
        {
            int hi = 0;
            for (int s = S - 1; s >= 0; --s)
                if (cm.amp[(size_t) f * S + s] > 0.0f || (f + 1 < F && cm.amp[(size_t) (f + 1) * S + s] > 0.0f)) { hi = s + 1; break; }
            cm.activeEnd[(size_t) f] = (uint16_t) hi;
        }

        // ---- 6. Residual = original - phase-coherent resynthesis of the kept partials.
        //         Either the prototype's overlap-add, or the real oscillator bank at the original
        //         pitch (which lands on the measured phases, so it subtracts cleanly).
        auto sines = opt.residualFromOscillators ? detail::renderSinesOriginal (*m, cm, n) : olaSines (kept, n, sr, m->N, m->hop);
        if (cancelled (cancel)) return false;
        auto& r = residuals[(size_t) c];
        r.resize ((size_t) n);
        for (int i = 0; i < n; ++i) r[(size_t) i] = x[i] - sines[(size_t) i];
        if (opt.noiseEnergyFill)
            oscSines[(size_t) c] = opt.residualFromOscillators ? std::move (sines) : detail::renderSinesOriginal (*m, cm, n);
        return true;
    };

    // Left and right are independent: analyse them in parallel.
    {
        bool ok = true;
        if (m->numChannels > 1)
        {
            auto right = std::async (std::launch::async, analyseChannel, 1);
            ok = analyseChannel (0);
            ok = right.get() && ok;
        }
        else
            ok = analyseChannel (0);
        if (! ok || cancelled (cancel)) return nullptr;
    }

        PROF ("ola");
    // ---- 7. Noise envelope of the residual: STFT, power per band, normalised so white noise
    //         of variance v gives v in every band.
    {
        const int Nn = m->noiseN, H = m->noiseHop, half = Nn / 2;
        juce::dsp::FFT fft (log2Int (Nn));
        std::vector<float> w ((size_t) Nn);
        double s2 = 0.0;
        for (int i = 0; i < Nn; ++i) { w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (twoPi * i / Nn)); s2 += (double) w[(size_t) i] * w[(size_t) i]; }
        const int NF = 1 + n / H;
        m->ch[0].numNoiseFrames = NF;
        if (m->numChannels > 1) m->ch[1].numNoiseFrames = NF;
        const int B = m->numBands;

        std::vector<std::vector<float>> spec ((size_t) m->numChannels, std::vector<float> ((size_t) (half + 1) * 2));
        std::vector<double> crossRe ((size_t) B, 0.0), powL ((size_t) B, 0.0), powR ((size_t) B, 0.0);
        std::vector<float> buf ((size_t) Nn * 2);
        std::vector<std::vector<float>> raw ((size_t) m->numChannels, std::vector<float> ((size_t) NF * B, 0.0f));

        for (int f = 0; f < NF; ++f)
        {
            if (cancelled (cancel)) return nullptr;
            for (int c = 0; c < m->numChannels; ++c)
            {
                // Band powers of a signal at this frame (normalised per bin and by the window).
                auto bandPowers = [&] (const float* sig, double* outP)
                {
                    std::fill (buf.begin(), buf.end(), 0.0f);
                    const int start = f * H - Nn / 2;
                    for (int j = 0; j < Nn; ++j)
                    {
                        const int i = start + j;
                        if (i >= 0 && i < n) buf[(size_t) j] = sig[i] * w[(size_t) j];
                    }
                    fft.performRealOnlyForwardTransform (buf.data(), true);
                    for (int b = 0; b < B; ++b)
                    {
                        double p = 0.0;
                        for (int k = edges[(size_t) b]; k < edges[(size_t) b + 1]; ++k)
                            p += (double) buf[(size_t) 2 * k] * buf[(size_t) 2 * k] + (double) buf[(size_t) 2 * k + 1] * buf[(size_t) 2 * k + 1];
                        outP[b] = p / (edges[(size_t) b + 1] - edges[(size_t) b]) / s2;
                    }
                };
                double pRes[512], pX[512], pS[512];
                if (opt.noiseEnergyFill)
                {
                    bandPowers (channels[c], pX);
                    bandPowers (oscSines[(size_t) c].data(), pS);
                }
                bandPowers (residuals[(size_t) c].data(), pRes);   // last, so buf holds the residual spectrum
                std::copy (buf.begin(), buf.begin() + (half + 1) * 2, spec[(size_t) c].begin());
                for (int b = 0; b < B; ++b)
                {
                    double p = pRes[b];
                    // Energy the oscillators fail to deliver (power domain) is added to the noise.
                    if (opt.noiseEnergyFill) p = std::max (p, pX[b] - pS[b]);
                    raw[(size_t) c][(size_t) f * B + b] = (float) p;
                }
            }
            if (m->numChannels > 1)
                for (int b = 0; b < B; ++b)
                    for (int k = edges[(size_t) b]; k < edges[(size_t) b + 1]; ++k)
                    {
                        const double lr = spec[0][(size_t) 2 * k], li = spec[0][(size_t) 2 * k + 1];
                        const double rr = spec[1][(size_t) 2 * k], ri = spec[1][(size_t) 2 * k + 1];
                        crossRe[(size_t) b] += lr * rr + li * ri;
                        powL[(size_t) b] += lr * lr + li * li;
                        powR[(size_t) b] += rr * rr + ri * ri;
                    }
        }

        // 3-frame temporal smoothing (as the prototype's noise model), then store amplitudes.
        for (int c = 0; c < m->numChannels; ++c)
        {
            auto& out = m->ch[c].noise;
            out.assign ((size_t) NF * B, 0.0f);
            const auto& in = raw[(size_t) c];
            for (int f = 0; f < NF; ++f)
                for (int b = 0; b < B; ++b)
                {
                    double acc = 0.0; int cnt = 0;
                    for (int d = -1; d <= 1; ++d)
                        if (f + d >= 0 && f + d < NF) { acc += in[(size_t) (f + d) * B + b]; ++cnt; }
                    out[(size_t) f * B + b] = (float) std::sqrt (acc / cnt);
                }
        }
        m->bandCoherence.assign ((size_t) B, 1.0f);
        if (m->numChannels > 1)
            for (int b = 0; b < B; ++b)
            {
                const double d = std::sqrt (powL[(size_t) b] * powR[(size_t) b]);
                m->bandCoherence[(size_t) b] = d > 0 ? (float) std::clamp (crossRe[(size_t) b] / d, -1.0, 1.0) : 1.0f;
            }
    }

        PROF ("noise");
    // ---- 8. Transient: the residual from the start to shortly after the onset.
    {
        float peak = 0.0f;
        for (int c = 0; c < m->numChannels; ++c)
            for (int i = 0; i < n; ++i) peak = std::max (peak, std::abs (channels[c][i]));
        int onset = 0;
        const float thr = peak * 0.05f;   // -26 dB
        while (onset < n)
        {
            bool hit = false;
            for (int c = 0; c < m->numChannels; ++c) hit = hit || std::abs (channels[c][onset]) > thr;
            if (hit) break;
            ++onset;
        }
        const int len = std::min (n, onset + (int) std::lround (opt.transientMs * 0.001 * sr));
        m->transientLength = len;
        m->transientFade = std::min (len, (int) std::lround (opt.transientFadeMs * 0.001 * sr));
        for (int c = 0; c < m->numChannels; ++c)
            m->ch[c].transient.assign (residuals[(size_t) c].begin(), residuals[(size_t) c].begin() + len);
    }

    PROF ("transient");
    if (profile) std::fputc ('\n', stderr);
    #undef PROF
    return m;
}
}
