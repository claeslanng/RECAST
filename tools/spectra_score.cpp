// spectra_score <original.wav> <candidate.wav> : similarity score (0-100) using the metric
// from the Python prototype's common.py (mel + envelope + linear-spectrogram dB errors).
#include <juce_audio_formats/juce_audio_formats.h>
#include "shared/Score.h"
#include <iostream>

using namespace juce;

static bool load (AudioFormatManager& fm, const File& f, AudioBuffer<float>& b, double& sr)
{
    std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
    if (! r) return false;
    b.setSize ((int) r->numChannels, (int) r->lengthInSamples);
    r->read (&b, 0, b.getNumSamples(), 0, true, true);
    sr = r->sampleRate;
    return true;
}

int main (int argc, char** argv)
{
    if (argc != 3) { std::cerr << "usage: spectra_score <original> <candidate>\n"; return 1; }
    AudioFormatManager fm;
    fm.registerBasicFormats();
    AudioBuffer<float> a, b;
    double sra = 0, srb = 0;
    const auto cwd = File::getCurrentWorkingDirectory();
    if (! load (fm, cwd.getChildFile (String::fromUTF8 (argv[1])), a, sra)) { std::cerr << "Can't read " << argv[1] << "\n"; return 1; }
    if (! load (fm, cwd.getChildFile (String::fromUTF8 (argv[2])), b, srb)) { std::cerr << "Can't read " << argv[2] << "\n"; return 1; }
    if (sra != srb) { std::cerr << "Sample rates differ\n"; return 1; }
    // Match length and channel count (the metric compares frame by frame).
    b.setSize (a.getNumChannels(), a.getNumSamples(), true, true);
    if (b.getNumChannels() > 1 && b.getMagnitude (1, 0, b.getNumSamples()) == 0.0f)
        b.copyFrom (1, 0, b, 0, 0, b.getNumSamples());
    const auto r = spectra::score::Target (a, sra).score (b);
    std::cout << "score " << String (r.score, 1) << "  (tone " << String (r.tone, 2) << " dB, attack " << String (r.attack, 2)
              << " dB, envelope " << String (r.envelope, 2) << " dB, detail " << String (r.detail, 2) << " dB)\n";
    return 0;
}
