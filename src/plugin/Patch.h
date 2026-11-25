#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "engine/Pitch.h"

namespace spectra
{
/** Everything the audio thread needs about one loaded sample. Immutable once published. */
struct Patch
{
    juce::String name;                 // file name without extension
    juce::String path;                 // original location (may no longer exist)
    juce::AudioBuffer<float> audio;    // original audio at its native rate (1 or 2 channels)
    double sampleRate = 44100.0;
    PitchResult pitch;

    double rootMidi() const { return hzToMidi (pitch.f0); }
};
}
