#pragma once
#include "Model.h"
#include <atomic>
#include <memory>
#include <vector>

namespace spectra
{
struct AnalysisOptions
{
    int    maxPeaks    = 256;    // per frame (as in the prototype)
    int    maxSlots    = 512;    // oscillators per channel
    double forcedF0    = 0.0;    // > 0: skip pitch detection
    double transientMs = 30.0;   // length of the stored attack residual after the onset
    double transientFadeMs = 8.0;
    bool   residualFromOscillators = false;  // true: residual against the oscillator bank instead of overlap-add
    double trackTolRel = 0.02;               // partial tracking: max frequency jump per frame, relative...
    double trackTolHz  = 10.0;               // ...or absolute (per 512-sample hop), whichever is larger
    double trackAmpWeight = 0.02;            // matching cost per dB of amplitude change
    int    noiseBands = 128;                 // ERB-spaced bands in the noise envelope
    bool   noiseEnergyFill = false;          // raise noise bands to cover energy the oscillators miss
    int    hopDivisor = 8;                   // sine frame hop = N / hopDivisor
};

/** Full offline analysis of 1 or 2 channels (left and right analysed separately).
    Returns nullptr if cancelled. Safe to call from any non-audio thread. */
std::unique_ptr<Model> analyse (const float* const* channels, int numChannels, int numSamples,
                                double sampleRate, const AnalysisOptions& = {},
                                const std::atomic<bool>* cancel = nullptr);

namespace detail
{
    struct Peak { float freq, amp, phase; };
    using PeakFrames = std::vector<std::vector<Peak>>;

    /** sines_channel() peak picking: Hann N, hop N/4, 2x zero-padded zero-phase FFT,
        threshold max(frame max - 80 dB, global max - 90 dB), parabolic interpolation. */
    PeakFrames findPeaks (const float* x, int n, double sr, int N, int maxPeaks,
                          const std::atomic<bool>* cancel = nullptr, int hop = 0);

    /** Phase-coherent windowed overlap-add of peaks (frame i centred at i*hop - N/2). */
    std::vector<float> olaSines (const PeakFrames&, int n, double sr, int N, int hop = 0);

    /** Band layout for the noise envelope: lower bin edge of each band plus a final edge. */
    std::vector<int> noiseBandEdges (int nfft, double sr, int wantedBands = 64);

    int sineWindowFor (double f0, double sr);
    std::vector<float> renderSinesOriginal (const Model&, const ChannelModel&, int n);
    int noiseFftFor (double sr);
}
}
