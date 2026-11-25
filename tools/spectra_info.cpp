// spectra_info <file-or-folder>...  : prints detected pitch for each audio file.
#include <juce_audio_formats/juce_audio_formats.h>
#include "engine/Pitch.h"
#include <iostream>
#include <juce_dsp/juce_dsp.h>
#include <algorithm>

int main (int argc, char** argv)
{
    using namespace juce;
    AudioFormatManager fm;
    fm.registerBasicFormats();
    Array<File> files;
    for (int i = 1; i < argc; ++i)
    {
        File f (String::fromUTF8 (argv[i]));
        if (f.isDirectory()) files.addArray (f.findChildFiles (File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac"));
        else files.add (f);
    }
    files.sort();
    for (auto& f : files)
    {
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
        if (! r) { std::cout << f.getFileName() << ": unreadable\n"; continue; }
        AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
        r->read (&b, 0, b.getNumSamples(), 0, true, true);
        const int ch = spectra::louderChannel (b.getArrayOfReadPointers(), b.getNumChannels(), b.getNumSamples());
        auto res = spectra::detectPitch (b.getReadPointer (ch), b.getNumSamples(), r->sampleRate);
        std::cout << f.getFileName().paddedRight (' ', 22) << (res.pitched ? "pitched  " : "UNPITCHED ")
                  << String (res.f0, 2) << " Hz  midi " << String (spectra::hzToMidi (res.f0), 2)
                  << "  voiced " << res.voicedFrames << "/" << res.activeFrames
                  << "  " << r->numChannels << "ch " << r->sampleRate << " Hz " << r->bitsPerSample << "bit\n";

        // Strongest spectral peaks around the loudest region (for checking octave errors).
        const int N = 16384;
        const float* x = b.getReadPointer (ch);
        int best = 0; double bestE = -1;
        for (int s0 = 0; s0 + N <= b.getNumSamples(); s0 += 2048)
        {
            double e = 0;
            for (int j = 0; j < N; ++j) e += x[s0 + j] * x[s0 + j];
            if (e > bestE) { bestE = e; best = s0; }
        }
        std::vector<float> buf (2 * N, 0.0f);
        for (int j = 0; j < N && best + j < b.getNumSamples(); ++j)
            buf[(size_t) j] = x[best + j] * (0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) j / N));
        dsp::FFT fft (14);
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        float mx = 1e-12f;
        for (int k = 1; k < N / 2; ++k) mx = std::max (mx, buf[(size_t) k]);
        std::cout << "    peaks:";
        int shown = 0;
        for (int k = 2; k < N / 2 - 1 && shown < 10; ++k)
            if (buf[(size_t) k] > buf[(size_t) k - 1] && buf[(size_t) k] >= buf[(size_t) k + 1] && buf[(size_t) k] > mx * 0.03f)
            {
                std::cout << " " << String (k * r->sampleRate / N, 0) << "Hz(" << String (Decibels::gainToDecibels (buf[(size_t) k] / mx), 0) << ")";
                ++shown;
            }
        std::cout << "\n";
    }
    return 0;
}
