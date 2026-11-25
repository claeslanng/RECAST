#pragma once
#include <vector>
#include <cstdint>
#include <string>
#include <cmath>
#include <algorithm>

namespace spectra
{
/** Analysis result for one audio channel.

    Partials are stored on a dense [frame][slot] grid. A "slot" is one oscillator:
    each tracked partial lives in one slot for its whole life, so a slot's values
    are continuous from frame to frame. Slots are sorted by importance, so the
    first N slots are the N most important partials ("Partials" knob = slot limit). */
struct ChannelModel
{
    int numFrames = 0;
    int numSlots  = 0;

    std::vector<float> amp;      // [f * numSlots + s] linear peak amplitude at frame centre, 0 = silent
    std::vector<float> ratio;    // [f * numSlots + s] frequency / f0 to use from frame f to f+1
    std::vector<float> phase;    // [f * numSlots + s] measured phase at the frame centre (radians)
    std::vector<uint16_t> activeEnd; // [f] 1 + highest slot that is active at frame f or f+1

    // Noise layer: spectral envelope of the residual on its own frame grid.
    std::vector<float> noise;    // [nf * numBands + b] amplitude per FFT bin (linear)
    int numNoiseFrames = 0;

    // Transient layer: the first few ms of the residual, played back as a sample.
    std::vector<float> transient;

    // Spectral envelope of the partials per sine frame (dB on a log-frequency grid), used by
    // formant shift / preserve. [f * formantPoints + e]
    std::vector<float> formant;

    static constexpr int formantPoints = 96;
    static constexpr float formantMinHz = 40.0f, formantMaxHz = 20000.0f;

    float a (int f, int s) const     { return amp[(size_t) f * numSlots + s]; }
    float r (int f, int s) const     { return ratio[(size_t) f * numSlots + s]; }
    float ph (int f, int s) const    { return phase[(size_t) f * numSlots + s]; }

    /** Envelope in dB for frame f at a frequency given as log2(Hz) (fast path for the synth). */
    float envelopeDbLog2 (int f, float log2Hz) const noexcept
    {
        constexpr float lo = 5.321928f;                 // log2 (40)
        constexpr float span = 14.287712f - 5.321928f;  // log2 (20000) - log2 (40)
        float e = (log2Hz - lo) * ((formantPoints - 1) / span);
        e = e < 0.0f ? 0.0f : (e > formantPoints - 1 ? (float) (formantPoints - 1) : e);
        const int i = e >= formantPoints - 1 ? formantPoints - 2 : (int) e;
        const float fr = e - (float) i;
        const float* row = formant.data() + (size_t) f * formantPoints;
        return row[i] + fr * (row[i + 1] - row[i]);
    }

    /** Envelope in dB at frequency hz for frame f (linear interpolation on the log grid). */
    float envelopeDb (int f, double hz) const noexcept
    {
        if (formant.empty()) return 0.0f;
        static const double lo = std::log2 ((double) formantMinHz), span = std::log2 ((double) formantMaxHz) - lo;
        double e = (std::log2 (std::max (hz, 1.0)) - lo) / span * (formantPoints - 1);
        e = e < 0.0 ? 0.0 : (e > formantPoints - 1 ? formantPoints - 1 : e);
        const int i = std::min ((int) e, formantPoints - 2);
        const float fr = (float) (e - i);
        const float* row = formant.data() + (size_t) f * formantPoints;
        return row[i] + fr * (row[i + 1] - row[i]);
    }
};

struct Model
{
    // Timing (analysis grid; independent of the playback sample rate)
    double sampleRate = 44100.0;  // rate the analysis ran at
    int    N   = 2048;            // sine analysis window
    int    hop = 512;             // sine frame hop; frame i is centred at sample i*hop - N/2
    int    noiseN = 1024;         // noise STFT size
    int    noiseHop = 256;        // noise frame j is centred at sample j*noiseHop
    int    numSamples = 0;        // original length
    double f0 = 130.8128;
    bool   pitched = false;

    // Noise bands: shared layout for all channels. Band b covers bins [bandLo[b], bandLo[b+1]).
    int numBands = 0;
    std::vector<float> bandCentreHz;   // centre frequency of each band
    std::vector<float> bandCoherence;  // L/R correlation of the residual per band (-1..1), stereo only

    // Transient layer
    int transientLength = 0;      // samples at sampleRate
    int transientFade = 0;        // crossfade length at the end of the transient

    int numChannels = 0;
    ChannelModel ch[2];

    double lengthSeconds() const { return numSamples / sampleRate; }
    double frameTime (double frame) const { return (frame * hop - N * 0.5) / sampleRate; }
    double timeToFrame (double seconds) const { return (seconds * sampleRate + N * 0.5) / hop; }
    double timeToNoiseFrame (double seconds) const { return seconds * sampleRate / noiseHop; }
    int maxSlots() const { int m = 0; for (int c = 0; c < numChannels; ++c) m = m > ch[c].numSlots ? m : ch[c].numSlots; return m; }
};
}
