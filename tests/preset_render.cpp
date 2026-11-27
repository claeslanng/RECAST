// recast_presetrender <preset.recast> <out.wav> [seconds] [note|root]
// Loads a preset into the real processor, holds one note, writes the result and reports clicks:
// the largest sample-to-sample jump compared with the typical (99th percentile) jump, and where.
#include <juce_audio_formats/juce_audio_formats.h>
#include "plugin/PluginProcessor.h"
#include "engine/LoopFinder.h"
#include <iostream>

using namespace juce;

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    if (argc < 3) { std::cerr << "usage: recast_presetrender <preset> <out.wav> [seconds] [note]\n"; return 1; }
    const auto cwd = File::getCurrentWorkingDirectory();
    const File preset = cwd.getChildFile (String::fromUTF8 (argv[1]));
    const File out = cwd.getChildFile (String::fromUTF8 (argv[2]));
    const double seconds = argc > 3 ? String (argv[3]).getDoubleValue() : 10.0;

    const double rate = 48000.0;
    const int block = 512;
    recast::RecastProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, block);
    proc.prepareToPlay (rate, block);
    if (! proc.loadPreset (preset)) { std::cerr << "can't load preset\n"; return 1; }
    while (proc.isLoading (0) || proc.isLoading (1)) Thread::sleep (20);
    auto pt = proc.getPatch (0);
    if (pt == nullptr) { std::cerr << "preset has no sample A\n"; return 1; }
    bool find = false;
    for (int i = 1; i < argc; ++i) find = find || String (argv[i]) == "--find";
    if (find) proc.findLoop();   // use the automatically found loop points
    const int note = argc > 4 && String (argv[4]) != "--find" ? String (argv[4]).getIntValue() : (int) std::lround (pt->rootMidi());

    std::cout << "preset " << preset.getFileName() << ": A = " << pt->name << " (" << String (pt->model->lengthSeconds(), 2) << " s)\n  params:";
    for (auto* p : proc.getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (p))
            if (std::abs (rp->getValue() - rp->getDefaultValue()) > 1e-4f)
                std::cout << " " << rp->getParameterID() << "=" << rp->getCurrentValueAsText();
    std::cout << "\n";

    if (proc.state.getRawParameterValue (recast::param::loop)->load() > 0.5f)
    {
        recast::LoopFinder lf (*pt->model);
        const double ls = proc.state.getRawParameterValue (recast::param::loopStart)->load();
        const double le = proc.state.getRawParameterValue (recast::param::loopEnd)->load();
        const auto sn = lf.snap (ls, le);
        const auto best = lf.findBest();
        std::cout << "  loop match cost: yours " << String (lf.matchCost (ls, le), 2) << " (" << String (ls * 100, 1) << "-" << String (le * 100, 1)
                  << " %), snapped " << String (lf.matchCost (sn.start, sn.end), 2) << " (" << String (sn.start * 100, 1) << "-" << String (sn.end * 100, 1)
                  << " %), found " << String (lf.matchCost (best.start, best.end), 2) << " (" << String (best.start * 100, 1) << "-" << String (best.end * 100, 1) << " %)" << std::endl;
    }
    const int total = (int) (seconds * rate);
    AudioBuffer<float> all (2, total), buf (2, block);
    for (int pos = 0; pos < total; pos += block)
    {
        MidiBuffer midi;
        if (pos == 0) midi.addEvent (MidiMessage::noteOn (1, note, 0.9f), 0);
        buf.clear();
        proc.processBlock (buf, midi);
        for (int c = 0; c < 2; ++c) all.copyFrom (c, pos, buf, c, 0, jmin (block, total - pos));
    }

    // Click detector on the held part (skip the first 0.3 s attack).
    const int skip = (int) (0.3 * rate);
    std::vector<float> d;
    int maxAt = 0;
    float maxD = 0;
    for (int c = 0; c < 2; ++c)
        for (int i = skip + 1; i < total; ++i)
        {
            const float v = std::abs (all.getSample (c, i) - all.getSample (c, i - 1));
            d.push_back (v);
            if (v > maxD) { maxD = v; maxAt = i; }
        }
    std::nth_element (d.begin(), d.begin() + (long) (d.size() * 0.99), d.end());
    const float p99 = d[(size_t) (d.size() * 0.99)];
    // Level dips: RMS per 10 ms window relative to the median window.
    std::vector<float> rms;
    for (int i = skip; i + 480 <= total; i += 480) rms.push_back (all.getRMSLevel (0, i, 480));
    std::vector<float> sorted = rms;
    std::sort (sorted.begin(), sorted.end());
    const float med = sorted[sorted.size() / 2] + 1e-9f;
    int dips = 0;
    for (float r : rms) dips += r < med * 0.5f ? 1 : 0;
    std::cout << "  click ratio " << String (maxD / (p99 + 1e-9f), 1) << " (max jump at " << String (maxAt / rate, 3)
              << " s), 10 ms windows below -6 dB of median: " << dips << " of " << rms.size() << "\n";

    // Tick detector: energy of the second difference (a crude high-pass) per 2 ms window,
    // flagged when it jumps > 8 dB above the median of the surrounding 100 ms.
    {
        const int win = (int) (0.002 * rate);
        std::vector<double> e;
        for (int i = skip + 2; i + win <= total; i += win)
        {
            double acc = 0;
            for (int j = i; j < i + win; ++j)
                for (int c = 0; c < 2; ++c)
                {
                    const double hp = all.getSample (c, j) - 2.0 * all.getSample (c, j - 1) + all.getSample (c, j - 2);
                    acc += hp * hp;
                }
            e.push_back (acc + 1e-12);
        }
        int ticks = 0;
        String where;
        for (size_t k = 25; k + 25 < e.size(); ++k)
        {
            std::vector<double> nb (e.begin() + (long) k - 25, e.begin() + (long) k + 25);
            std::nth_element (nb.begin(), nb.begin() + 25, nb.end());
            const double db = 10.0 * std::log10 (e[k] / nb[25]);
            if (db > 8.0)
            {
                ++ticks;
                if (ticks <= 12) where << String ((skip + 2 + (double) k * win) / rate, 3) << "s(" << String (db, 0) << "dB) ";
                k += 5;
            }
        }
        std::cout << "  ticks: " << ticks << "  " << where << "\n";
        if (auto* lp = proc.state.getRawParameterValue (recast::param::loop); lp != nullptr && lp->load() > 0.5f)
        {
            const double len = pt->model->lengthSeconds();
            const double ls = proc.state.getRawParameterValue (recast::param::loopStart)->load() * len;
            const double le = proc.state.getRawParameterValue (recast::param::loopEnd)->load() * len;
            const double sp = proc.state.getRawParameterValue (recast::param::speed)->load();
            String wraps;
            for (double t = le / sp; t < seconds && wraps.length() < 120; t += (le - ls) / sp) wraps << String (t, 3) << " ";
            std::cout << "  loop wraps at: " << wraps << "\n";
        }
    }

    out.deleteFile();
    std::unique_ptr<OutputStream> os (out.createOutputStream());
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (os, AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)));
    if (w) w->writeFromAudioSampleBuffer (all, 0, total);
    return 0;
}
