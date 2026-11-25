// spectra_render: analyse audio files with the SPECTRA engine and resynthesise them.
//
//   spectra_render [options] <file or folder> ...
//     --out <dir>        output folder (default: renders)
//     --mode engine|proto  engine = the plugin's real synth (default); proto = C++ port of the Python prototype
//     --semis 0,-12,12   transpositions to render (default 0)
//     --score            score the 0-semitone render against the original (common.py metric)
//     --layers           also write sines-only and noise-only renders
//     --nowav            don't write any WAV files
#include <juce_audio_formats/juce_audio_formats.h>
#include "engine/Analysis.h"
#include "engine/Synth.h"
#include "engine/Serialization.h"
#include "shared/Score.h"
#include "shared/Proto.h"
#include <iostream>
#include <iomanip>

using namespace juce;
using namespace spectra;

static bool writeWav (const File& f, const AudioBuffer<float>& b, double sr)
{
    f.deleteFile();
    WavAudioFormat wav;
    std::unique_ptr<OutputStream> os (f.createOutputStream());
    if (os == nullptr) return false;
    auto opts = AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (b.getNumChannels()).withBitsPerSample (24);
    std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (os, opts));
    if (w == nullptr) return false;
    return w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

static String fmt (double v, int d = 1) { return String (v, d); }

int main (int argc, char** argv)
{
    File outDir = File::getCurrentWorkingDirectory().getChildFile ("renders");
    String mode = "engine";
    Array<double> semis { 0.0 };
    bool doScore = false, layers = false, noWav = false;
    AnalysisOptions analysisOpts;
    VoiceSettings voiceOpts;
    bool selfTest = false;
    bool diag = false, roundTrip = false;
    Array<File> inputs;

    for (int i = 1; i < argc; ++i)
    {
        const String a = String::fromUTF8 (argv[i]);
        if (a == "--out" && i + 1 < argc) outDir = File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[++i]));
        else if (a == "--mode" && i + 1 < argc) mode = String::fromUTF8 (argv[++i]);
        else if (a == "--semis" && i + 1 < argc)
        {
            semis.clear();
            for (auto& s : StringArray::fromTokens (String::fromUTF8 (argv[++i]), ",", "")) semis.add (s.getDoubleValue());
        }
        else if (a == "--transient" && i + 1 < argc) voiceOpts.transient = String (argv[++i]).getFloatValue();
        else if (a == "--transms" && i + 1 < argc) analysisOpts.transientMs = String (argv[++i]).getDoubleValue();
        else if (a == "--balance" && i + 1 < argc)
        {
            const float b = String (argv[++i]).getFloatValue();
            voiceOpts.harmGain = jmin (1.0f, 1.0f - b);
            voiceOpts.noiseGain = jmin (1.0f, 1.0f + b);
        }
        else if (a == "--selftest") selfTest = true;
        else if (a == "--fill") analysisOpts.noiseEnergyFill = true;
        else if (a == "--maxpeaks" && i + 1 < argc) analysisOpts.maxPeaks = String (argv[++i]).getIntValue();
        else if (a == "--resid" && i + 1 < argc) analysisOpts.residualFromOscillators = String::fromUTF8 (argv[++i]) != "ola";
        else if (a == "--tolrel" && i + 1 < argc) analysisOpts.trackTolRel = String (argv[++i]).getDoubleValue();
        else if (a == "--tolhz" && i + 1 < argc) analysisOpts.trackTolHz = String (argv[++i]).getDoubleValue();
        else if (a == "--ampw" && i + 1 < argc) analysisOpts.trackAmpWeight = String (argv[++i]).getDoubleValue();
        else if (a == "--diag") diag = true;
        else if (a == "--roundtrip") roundTrip = true;
        else if (a == "--hopdiv" && i + 1 < argc) analysisOpts.hopDivisor = String (argv[++i]).getIntValue();
        else if (a == "--bands" && i + 1 < argc) analysisOpts.noiseBands = String (argv[++i]).getIntValue();
        else if (a == "--score") doScore = true;
        else if (a == "--layers") layers = true;
        else if (a == "--nowav") noWav = true;
        else
        {
            File f = File::getCurrentWorkingDirectory().getChildFile (a);
            if (f.isDirectory()) inputs.addArray (f.findChildFiles (File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac"));
            else if (f.existsAsFile()) inputs.add (f);
            else { std::cerr << "Not found: " << a << "\n"; return 1; }
        }
    }
    if (selfTest)
    {
        // Noise-layer calibration: white and low-passed noise in, compare loudness and spectrum out.
        const double sr = 44100.0;
        const int n = (int) (3.0 * sr);
        Random rng (42);
        for (int kind = 0; kind < 3; ++kind)
        {
            AudioBuffer<float> y (2, n);
            float lp[2] = { 0, 0 };
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c)
                {
                    float v = (rng.nextFloat() * 2.0f - 1.0f) * 0.3f;
                    if (kind == 1) { lp[c] += 0.05f * (v - lp[c]); v = lp[c] * 4.0f; }         // dark noise
                    if (kind == 2 && c == 1) v = y.getSample (0, i);                            // mono-in-stereo (coherent)
                    y.setSample (c, i, v);
                }
            auto m = analyse (y.getArrayOfReadPointers(), 2, n, sr, analysisOpts);
            VoiceSettings vs; vs.transient = 0.0f;
            auto r = renderNote (*m, sr, n, 0.0, vs);
            const int a0 = (int) (0.5 * sr), len = n - (int) sr;
            const double inRms = y.getRMSLevel (0, a0, len), outRms = r.getRMSLevel (0, a0, len);
            double corr = 0, e0 = 0, e1 = 0;
            for (int i = a0; i < a0 + len; ++i) { corr += r.getSample (0, i) * r.getSample (1, i); e0 += r.getSample (0, i) * r.getSample (0, i); e1 += r.getSample (1, i) * r.getSample (1, i); }
            const char* names[] = { "white noise      ", "dark noise       ", "mono noise in L+R" };
            std::cout << names[kind] << ": level out/in " << String (Decibels::gainToDecibels (outRms / inRms), 2) << " dB, "
                      << m->maxSlots() << " slots, L/R correlation of output " << String (corr / std::sqrt (e0 * e1 + 1e-20), 2)
                      << ", score " << String (score::Target (y, sr).score (r).score, 1) << std::endl;
        }
        return 0;
    }
    if (inputs.isEmpty())
    {
        std::cerr << "usage: spectra_render [--out dir] [--mode engine|proto] [--semis 0,-12,12] [--score] [--layers] [--nowav] <files or folders>\n";
        return 1;
    }
    inputs.sort();
    if (! noWav) outDir.createDirectory();

    AudioFormatManager fm;
    fm.registerBasicFormats();
    double total = 0.0;
    int scored = 0;

    if (doScore)
        std::cout << std::left << std::setw (20) << "sound" << std::right << std::setw (8) << "f0" << std::setw (7) << "score"
                  << std::setw (7) << "tone" << std::setw (8) << "attack" << std::setw (6) << "env" << std::setw (8) << "detail"
                  << std::setw (7) << "slots" << std::setw (9) << "anal ms" << "\n";

    for (auto& file : inputs)
    {
        std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (file));
        if (! reader) { std::cerr << "Can't read " << file.getFullPathName() << "\n"; continue; }
        const double sr = reader->sampleRate;
        AudioBuffer<float> y ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&y, 0, y.getNumSamples(), 0, true, true);
        const int n = y.getNumSamples();
        const String name = file.getFileNameWithoutExtension();

        const auto t0 = Time::getMillisecondCounterHiRes();
        auto model = analyse (y.getArrayOfReadPointers(), y.getNumChannels(), n, sr, analysisOpts);
        const double analMs = Time::getMillisecondCounterHiRes() - t0;
        if (roundTrip)
        {
            // Save/restore through the compact project format, then render from the restored model.
            const auto blob = serialiseModel (*model);
            auto restored = deserialiseModel (blob.getData(), blob.getSize());
            std::cout << name << ": stored analysis " << String (blob.getSize() / 1024.0, 0) << " KB" << (restored ? "" : "  (RESTORE FAILED)") << std::endl;
            if (restored) model = std::move (restored);
        }

        if (diag)
        {
            // Residual energy (dB re signal) per 0.25 s: original minus OLA sines vs minus oscillator sines.
            for (int c = 0; c < model->numChannels; ++c)
            {
                const float* x = y.getReadPointer (c);
                const auto ola = spectra::detail::olaSines (spectra::detail::findPeaks (x, n, sr, model->N, 256), n, sr, model->N);
                const auto osc = spectra::detail::renderSinesOriginal (*model, model->ch[c], n);
                std::cout << name << " ch" << c << " (ola/osc residual dB):";
                const int seg = (int) (sr / 4);
                for (int s0 = 0; s0 + seg <= n; s0 += seg)
                {
                    double ex = 0, eo = 0, ec = 0;
                    for (int i = s0; i < s0 + seg; ++i)
                    {
                        ex += (double) x[i] * x[i];
                        eo += (double) (x[i] - ola[(size_t) i]) * (x[i] - ola[(size_t) i]);
                        ec += (double) (x[i] - osc[(size_t) i]) * (x[i] - osc[(size_t) i]);
                    }
                    std::cout << " " << fmt (10 * std::log10 (eo / (ex + 1e-20) + 1e-20), 0) << "/" << fmt (10 * std::log10 (ec / (ex + 1e-20) + 1e-20), 0);
                }
                std::cout << std::endl;
            }
        }

        for (double st : semis)
        {
            AudioBuffer<float> out;
            if (mode == "proto")
            {
                if (st != 0.0) continue;   // the prototype can't transpose
                out = proto::spectra (y, sr, model->f0);
            }
            else if (mode == "hybrid")
            {
                // Engine sines + the prototype's noise model on the residual against them.
                if (st != 0.0) continue;
                VoiceSettings vs; vs.noiseGain = 0.0f; vs.transient = 0.0f;
                out = renderNote (*model, sr, n, 0.0, vs);
                out.setSize (y.getNumChannels(), n, true);
                for (int c = 0; c < y.getNumChannels(); ++c)
                {
                    std::vector<float> res ((size_t) n);
                    for (int i = 0; i < n; ++i) res[(size_t) i] = y.getSample (c, i) - out.getSample (c, i);
                    const auto nz = proto::noiseChannel (res, (uint32_t) c);
                    for (int i = 0; i < n; ++i) out.addSample (c, i, nz[(size_t) i]);
                }
            }
            else
                out = renderNote (*model, sr, n, st, voiceOpts);

            if (y.getNumChannels() == 1 && out.getNumChannels() == 2)
                out.setSize (1, n, true);

            const String tag = mode + (st == 0.0 ? String (" +0") : (st > 0 ? " +" : " ") + String (st, 0));
            if (! noWav)
                writeWav (outDir.getChildFile (name + " [" + tag + "].wav"), out, sr);

            if (doScore && st == 0.0)
            {
                score::Target target (y, sr);
                const auto r = target.score (out);
                total += r.score; ++scored;
                std::cout << std::left << std::setw (20) << name.substring (0, 19) << std::right
                          << std::setw (8) << fmt (model->f0) << std::setw (7) << fmt (r.score)
                          << std::setw (7) << fmt (r.tone, 2) << std::setw (8) << fmt (r.attack, 2) << std::setw (6) << fmt (r.envelope, 2)
                          << std::setw (8) << fmt (r.detail, 2) << std::setw (7) << model->maxSlots() << std::setw (9) << fmt (analMs, 0) << "\n";
            }
        }

        if (layers && mode == "engine" && ! noWav)
        {
            VoiceSettings s;
            s.noiseGain = 0.0f; s.transient = 0.0f;
            writeWav (outDir.getChildFile (name + " [sines].wav"), renderNote (*model, sr, n, 0.0, s), sr);
            s = {}; s.harmGain = 0.0f; s.transient = 0.0f;
            writeWav (outDir.getChildFile (name + " [noise].wav"), renderNote (*model, sr, n, 0.0, s), sr);
        }
    }
    if (doScore && scored > 0)
        std::cout << "AVERAGE " << fmt (total / scored) << "  (" << scored << " sounds)\n";
    return 0;
}
