// spectra_plugintest <sample> [out.wav]
// Drives the real SpectraProcessor like a host would: loads a sample, waits for the analysis,
// then plays chords, a melody with glide, pitch bend, sustain pedal and > 16 notes (stealing).
// Checks that audio comes out, stays finite and that state save/restore round-trips.
#include <juce_audio_formats/juce_audio_formats.h>
#include "plugin/PluginProcessor.h"
#include <iostream>

using namespace juce;

static int failures = 0;
static void check (bool ok, const String& what)
{
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << "\n";
    if (! ok) ++failures;
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    if (argc < 2) { std::cerr << "usage: spectra_plugintest <sample> [out.wav]\n"; return 1; }
    const File sample = File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[1]));
    const File out = argc > 2 ? File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[2])) : File();

    const double rate = 48000.0;
    const int block = 480;
    auto proc = std::make_unique<spectra::SpectraProcessor>();
    proc->setPlayConfigDetails (0, 2, rate, block);
    proc->prepareToPlay (rate, block);
    proc->loadSample (0, sample);
    const auto t0 = Time::getMillisecondCounter();
    while (proc->isLoading (0) && Time::getMillisecondCounter() - t0 < 30000) Thread::sleep (20);
    auto patch = proc->getPatch (0);
    check (patch != nullptr, "sample analysed in " + String (Time::getMillisecondCounter() - t0) + " ms: " + proc->getLastError());
    if (patch == nullptr) return 1;
    std::cout << "  root " << patch->rootMidi() << ", " << patch->model->maxSlots() << " slots\n";

    // Script: (time s, type, note, value)
    struct Ev { double t; int type; int note; float val; };   // type 0 on, 1 off, 2 bend(-1..1), 3 pedal
    std::vector<Ev> evs;
    const int root = (int) std::lround (patch->rootMidi());
    for (int n : { 0, 4, 7, 12 }) evs.push_back ({ 0.0, 0, root + n, 0.8f });          // chord
    for (int n : { 0, 4, 7, 12 }) evs.push_back ({ 1.5, 1, root + n, 0 });
    evs.push_back ({ 1.6, 0, root - 12, 1.0f });                                       // octave down
    evs.push_back ({ 2.2, 2, 0, 1.0f });                                               // bend up 2 st
    evs.push_back ({ 2.8, 2, 0, 0.0f });
    evs.push_back ({ 3.0, 1, root - 12, 0 });
    evs.push_back ({ 3.1, 3, 0, 1.0f });                                               // pedal down
    for (int i = 0; i < 20; ++i)                                                       // 20 notes > 16 voices
    {
        evs.push_back ({ 3.1 + i * 0.05, 0, root - 12 + i * 2, 0.3f + 0.035f * i });
        evs.push_back ({ 3.15 + i * 0.05, 1, root - 12 + i * 2, 0 });
    }
    evs.push_back ({ 4.6, 3, 0, 0.0f });                                               // pedal up
    evs.push_back ({ 5.0, 0, root + 12, 0.9f });                                       // octave up
    evs.push_back ({ 6.0, 1, root + 12, 0 });

    const double total = 7.0;
    const int numBlocks = (int) (total * rate / block);
    AudioBuffer<float> rendered (2, numBlocks * block), buf (2, block);
    rendered.clear();
    float peak = 0.0f;
    bool finite = true;
    int maxVoices = 0;
    for (int b = 0; b < numBlocks; ++b)
    {
        MidiBuffer midi;
        const double bt0 = b * block / rate, bt1 = (b + 1) * block / rate;
        for (auto& e : evs)
            if (e.t >= bt0 && e.t < bt1)
            {
                const int pos = (int) ((e.t - bt0) * rate);
                if (e.type == 0) midi.addEvent (MidiMessage::noteOn (1, e.note, e.val), pos);
                if (e.type == 1) midi.addEvent (MidiMessage::noteOff (1, e.note), pos);
                if (e.type == 2) midi.addEvent (MidiMessage::pitchWheel (1, jlimit (0, 16383, (int) (8192 + e.val * 8191))), pos);
                if (e.type == 3) midi.addEvent (MidiMessage::controllerEvent (1, 64, e.val > 0.5f ? 127 : 0), pos);
            }
        buf.clear();
        proc->processBlock (buf, midi);
        for (int c = 0; c < 2; ++c)
        {
            rendered.copyFrom (c, b * block, buf, c, 0, block);
            for (int i = 0; i < block; ++i) finite = finite && std::isfinite (buf.getSample (c, i));
        }
        peak = jmax (peak, buf.getMagnitude (0, block));
        int active = 0;
        for (auto& t : proc->voiceTimes) active += t.load() >= 0.0f ? 1 : 0;
        maxVoices = jmax (maxVoices, active);
    }
    check (finite, "output is finite");
    check (peak > 0.01f, "sound comes out (peak " + String (peak, 3) + ")");
    check (maxVoices <= spectra::SpectraProcessor::voicePool, "voice count bounded (max " + String (maxVoices) + " incl. fading)");
    check (rendered.getRMSLevel (0, (int) (6.8 * rate), (int) (0.15 * rate)) < 1e-4f, "silent after all notes released");
    std::cout << "  CPU load (smoothed) " << String (proc->cpuLoad.load() * 100.0f, 1) << " %\n";

    // State round trip into a fresh instance: the analysis is stored in the state, so the
    // sample must be back immediately, without re-reading the original file.
    MemoryBlock st;
    proc->getStateInformation (st);
    std::cout << "  project state size " << String (st.getSize() / 1024.0, 0) << " KB" << std::endl;
    auto proc2 = std::make_unique<spectra::SpectraProcessor>();
    proc2->setPlayConfigDetails (0, 2, rate, block);
    proc2->prepareToPlay (rate, block);
    proc2->setStateInformation (st.getData(), (int) st.getSize());
    check (! proc2->isLoading (0) && proc2->getPatch (0) != nullptr && proc2->getPatch (0)->name == patch->name,
           "state restores the sample instantly from the stored analysis");
    if (auto p2 = proc2->getPatch (0))
        check (p2->model->maxSlots() == patch->model->maxSlots() && std::abs (p2->model->f0 - patch->model->f0) < 1e-6,
               "restored model matches (slots, pitch)");

    // Presets: factory preset changes parameters, user preset file round-trips.
    proc2->applyFactoryPreset (2);   // Frozen Drone
    check (proc2->state.getRawParameterValue (spectra::param::freeze)->load() > 0.5f && proc2->getPresetName() == "Frozen Drone",
           "factory preset applies");
    proc2->applyFactoryPreset (0);
    proc2->stepPreset (+1);
    check (proc2->getPresetName() == "Faithful", "next-preset arrow goes Init -> Faithful");
    proc2->stepPreset (-1);
    check (proc2->getPresetName() == "Init", "previous-preset arrow goes back to Init");
    check (spectra::SpectraProcessor::getFactoryPresetNames().size() == 24, "24 factory presets");
    proc2->applyFactoryPreset (2);   // Frozen Drone again for the file test
    const File presetFile = File::getSpecialLocation (File::tempDirectory).getChildFile ("spectra_test.spectra");
    check (proc2->savePreset (presetFile), "preset saves");
    auto proc3 = std::make_unique<spectra::SpectraProcessor>();
    proc3->setPlayConfigDetails (0, 2, rate, block);
    proc3->prepareToPlay (rate, block);
    check (proc3->loadPreset (presetFile) && proc3->getPatch (0) != nullptr
           && proc3->state.getRawParameterValue (spectra::param::freeze)->load() > 0.5f, "preset loads sample and settings");
    presetFile.deleteFile();
    proc3.reset();

    if (out != File())
    {
        rendered.applyGain (0.9f / jmax (0.01f, rendered.getMagnitude (0, rendered.getNumSamples())));
        out.deleteFile();
        std::unique_ptr<OutputStream> os (out.createOutputStream());
        WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (os, AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)));
        if (w) w->writeFromAudioSampleBuffer (rendered, 0, rendered.getNumSamples());
    }
    proc2.reset();
    proc.reset();
    std::cout << (failures == 0 ? "ALL PASSED\n" : "FAILURES: " + String (failures) + "\n");
    return failures == 0 ? 0 : 1;
}
