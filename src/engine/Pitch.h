#pragma once
#include <vector>

namespace spectra
{
struct PitchResult
{
    bool pitched = false;          // false for shakers, noise, etc.
    double f0 = 130.8128;          // Hz; C3 when unpitched
    int voicedFrames = 0;
    int activeFrames = 0;
    std::vector<float> track;      // per-frame f0 (0 = unvoiced), hop = 512 samples
};

/** YIN pitch detection (de Cheveigné & Kawahara 2002) with the median over voiced
    frames, mirroring common.detect_f0() in the Python prototype (fmin 40, fmax 2500). */
PitchResult detectPitch (const float* mono, int numSamples, double sampleRate,
                         double fmin = 40.0, double fmax = 2500.0);

/** Picks the louder channel the same way the prototype does. */
int louderChannel (const float* const* channels, int numChannels, int numSamples);

double hzToMidi (double hz);
double midiToHz (double midi);
}
