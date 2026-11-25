#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

namespace spectra::proto
{
/** C++ port of engines.spectra() from the Python prototype (phase-coherent OLA sines +
    smoothed random-phase STFT noise). Used to check that the score port reproduces the
    prototype's numbers, and as a quality reference for the real engine. */
juce::AudioBuffer<float> spectra (const juce::AudioBuffer<float>& y, double sr, double f0);
std::vector<float> noiseChannel (const std::vector<float>& residual, uint32_t seed);
}
