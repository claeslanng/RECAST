// spectra_bench <file> [--rate 48000] [--block 256] [--voices 16] [--seconds 4] [--wav out.wav]
// Plays a polyphonic chord through the real-time voice engine and reports CPU use per Quality setting.
#include <juce_audio_formats/juce_audio_formats.h>
#include "engine/Analysis.h"
#include "engine/Synth.h"
#include "engine/Pitch.h"
#include <iostream>

using namespace juce;
using namespace spectra;

int main (int argc, char** argv)
{
    double rate = 48000.0, seconds = 4.0;
    int block = 256, numVoices = 16;
    File wavOut, input, inputB;
    float morph = 0.0f, formant = 0.0f;
    bool loop = false, noNoise = false;
    for (int i = 1; i < argc; ++i)
    {
        const String a = String::fromUTF8 (argv[i]);
        if (a == "--rate" && i + 1 < argc) rate = String (argv[++i]).getDoubleValue();
        else if (a == "--block" && i + 1 < argc) block = String (argv[++i]).getIntValue();
        else if (a == "--voices" && i + 1 < argc) numVoices = String (argv[++i]).getIntValue();
        else if (a == "--seconds" && i + 1 < argc) seconds = String (argv[++i]).getDoubleValue();
        else if (a == "--b" && i + 1 < argc) inputB = File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[++i]));
        else if (a == "--morph" && i + 1 < argc) morph = String (argv[++i]).getFloatValue();
        else if (a == "--formant" && i + 1 < argc) formant = String (argv[++i]).getFloatValue();
        else if (a == "--loop") loop = true;
        else if (a == "--nonoise") noNoise = true;
        else if (a == "--wav" && i + 1 < argc) wavOut = File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[++i]));
        else input = File::getCurrentWorkingDirectory().getChildFile (a);
    }
    AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (input));
    if (! r) { std::cerr << "usage: spectra_bench <file> [--rate 48000] [--block 256] [--voices 16] [--seconds 4] [--wav out.wav]\n"; return 1; }
    AudioBuffer<float> y ((int) r->numChannels, (int) r->lengthInSamples);
    r->read (&y, 0, y.getNumSamples(), 0, true, true);
    auto model = analyse (y.getArrayOfReadPointers(), jmin (2, y.getNumChannels()), y.getNumSamples(), r->sampleRate);
    std::unique_ptr<Model> modelB;
    if (inputB != File())
    {
        std::unique_ptr<AudioFormatReader> rb (fm.createReaderFor (inputB));
        AudioBuffer<float> yb ((int) rb->numChannels, (int) rb->lengthInSamples);
        rb->read (&yb, 0, yb.getNumSamples(), 0, true, true);
        modelB = analyse (yb.getArrayOfReadPointers(), jmin (2, yb.getNumChannels()), yb.getNumSamples(), rb->sampleRate);
    }

    std::cout << input.getFileName() << ": " << model->numChannels << " ch, " << model->maxSlots() << " slots, "
              << numVoices << " voices, " << rate << " Hz, block " << block << "\n";

    const int total = (int) (seconds * rate);
    for (int limit : { 64, 128, 256, 512 })
    {
        std::vector<Voice> voices ((size_t) numVoices);
        VoiceSettings s;
        s.outRate = rate;
        s.partialLimit = limit;
        s.loop = false;
        s.speed = (float) (model->lengthSeconds() / seconds * 0.98);   // stay inside the sample for the whole run
        s.release = 0.5f;
        s.morph = morph;
        s.formantSemis = formant;
        if (noNoise) s.noiseGain = 0.0f;
        if (loop) { s.loop = true; s.loopStart = 0.3f; s.loopEnd = 0.6f; s.loopFade = 0.4f; s.speed = 1.0f; }
        for (auto& v : voices) v.prepare (rate, 512);
        const double root = hzToMidi (model->f0);
        for (int i = 0; i < numVoices; ++i)
            voices[(size_t) i].start (model.get(), modelB.get(), (int) std::lround (root) - 12 + (i * 24) / std::max (1, numVoices - 1),
                                      0.8f, s, -1.0, (uint64_t) i + 1, (uint32_t) i + 1);

        AudioBuffer<float> out (2, total);
        out.clear();
        const auto t0 = Time::getHighResolutionTicks();
        for (int pos = 0; pos < total; pos += block)
        {
            const int n = jmin (block, total - pos);
            for (auto& v : voices)
                if (v.isActive()) v.render (out.getWritePointer (0, pos), out.getWritePointer (1, pos), n, s);
        }
        const double secs = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0);
        int stillActive = 0;
        for (auto& v : voices) stillActive += v.isActive() ? 1 : 0;
        std::cout << "  max " << String (limit).paddedLeft (' ', 3) << " partials: " << String (100.0 * secs / seconds, 1)
                  << " % of one CPU core  (" << String (secs * 1000.0 / (seconds * rate / block), 3) << " ms per block, "
                  << stillActive << " voices still sounding, peak " << String (out.getMagnitude (0, total), 2) << ")\n";

        if (limit == 512 && wavOut != File())
        {
            out.applyGain (0.9f / jmax (0.001f, out.getMagnitude (0, total)));
            wavOut.deleteFile();
            std::unique_ptr<OutputStream> os (wavOut.createOutputStream());
            WavAudioFormat wav;
            std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (os, AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)));
            if (w) w->writeFromAudioSampleBuffer (out, 0, total);
        }
    }
    return 0;
}
