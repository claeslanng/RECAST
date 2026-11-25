#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace spectra::score
{
/** C++ port of common.py's Target / score(): mel (fine + coarse), energy envelope and
    linear-spectrogram dB errors, combined as 100 * 2^(-D/6). Matches librosa defaults
    (centred STFT with zero padding, periodic Hann, Slaney mel filters). */
struct Result
{
    double score = 0, tone = 0, attack = 0, envelope = 0, detail = 0, D = 0;
};

using Matrix = std::vector<std::vector<double>>;   // [row][col]

class Target
{
public:
    Target (const juce::AudioBuffer<float>& y, double sr);
    Result score (const juce::AudioBuffer<float>& r) const;

private:
    double sr;
    int n;
    Matrix fine, coarse, detail;
    std::vector<double> env;
};
}
