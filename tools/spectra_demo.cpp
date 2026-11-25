// spectra_demo <A.wav> [B.wav] [--out dir]
// Renders the milestone-5 features (stretch, freeze, loop, formant, morph) through the real voice
// engine and prints simple numeric checks: length, click detector, spectral centroid.
#include <juce_audio_formats/juce_audio_formats.h>
#include "engine/Analysis.h"
#include "engine/Synth.h"
#include "engine/Pitch.h"
#include <iostream>

using namespace juce;
using namespace spectra;

static void writeWav (const File& f, const AudioBuffer<float>& b, double sr)
{
    f.deleteFile();
    std::unique_ptr<OutputStream> os (f.createOutputStream());
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (os, AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24)));
    if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

static std::unique_ptr<Model> load (const File& f, double& sr)
{
    AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
    if (! r) return nullptr;
    AudioBuffer<float> y ((int) r->numChannels, (int) r->lengthInSamples);
    r->read (&y, 0, y.getNumSamples(), 0, true, true);
    sr = r->sampleRate;
    return analyse (y.getArrayOfReadPointers(), jmin (2, y.getNumChannels()), y.getNumSamples(), sr);
}

/** Renders one held note, letting a callback change the settings per 256-sample block. */
static AudioBuffer<float> render (const Model& a, const Model* b, double sr, double seconds, double semis,
                                  std::function<void (VoiceSettings&, double)> automate)
{
    const int n = (int) (seconds * sr);
    AudioBuffer<float> out (2, n);
    out.clear();
    Voice v;
    v.prepare (sr, 512);
    VoiceSettings s;
    s.outRate = sr; s.attack = 0.0f; s.release = 0.05f; s.velSens = 0.0f;
    automate (s, 0.0);
    const double root = hzToMidi (a.f0);
    const int key = (int) std::lround (root + semis);
    s.bendSemis = (float) (root + semis - key);
    v.start (&a, b, key, 1.0f, s, -1.0, 1, 7);
    for (int i = 0; i < n; i += 256)
    {
        automate (s, (double) i / n);
        s.bendSemis = (float) (root + semis - key);
        v.render (out.getWritePointer (0, i), out.getWritePointer (1, i), jmin (256, n - i), s);
    }
    return out;
}

/** Ratio of the largest sample-to-sample jump to the typical one (clicks show up as spikes). */
static double clickiness (const AudioBuffer<float>& b)
{
    std::vector<float> d;
    const float* x = b.getReadPointer (0);
    for (int i = 1; i < b.getNumSamples(); ++i) d.push_back (std::abs (x[i] - x[i - 1]));
    if (d.empty()) return 0;
    std::vector<float> s = d;
    std::nth_element (s.begin(), s.begin() + (long) (s.size() * 0.99), s.end());
    const double p99 = s[(size_t) (s.size() * 0.99)];
    return *std::max_element (d.begin(), d.end()) / (p99 + 1e-12);
}

static double lastAudible (const AudioBuffer<float>& b, double sr)
{
    const float peak = b.getMagnitude (0, b.getNumSamples());
    for (int i = b.getNumSamples() - 1; i >= 0; --i)
        if (std::abs (b.getSample (0, i)) > peak * 0.01f) return i / sr;
    return 0;
}

static double centroid (const AudioBuffer<float>& b, double sr)
{
    const int N = 8192;
    juce::dsp::FFT fft (13);
    double num = 0, den = 0;
    for (int s0 = 0; s0 + N <= b.getNumSamples(); s0 += N / 2)
    {
        std::vector<float> buf (2 * N, 0.0f);
        for (int j = 0; j < N; ++j) buf[(size_t) j] = b.getSample (0, s0 + j) * (0.5f - 0.5f * std::cos (6.2831853f * j / N));
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        for (int k = 1; k < N / 2; ++k) { const double p = (double) buf[(size_t) k] * buf[(size_t) k]; num += p * k * sr / N; den += p; }
    }
    return den > 0 ? num / den : 0;
}

int main (int argc, char** argv)
{
    File outDir = File::getCurrentWorkingDirectory().getChildFile ("renders/m5");
    Array<File> in;
    for (int i = 1; i < argc; ++i)
    {
        const String a = String::fromUTF8 (argv[i]);
        if (a == "--out" && i + 1 < argc) outDir = File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[++i]));
        else in.add (File::getCurrentWorkingDirectory().getChildFile (a));
    }
    if (in.isEmpty()) { std::cerr << "usage: spectra_demo <A.wav> [B.wav] [--out dir]\n"; return 1; }
    outDir.createDirectory();
    double sr = 44100, srB = 44100;
    auto A = load (in[0], sr);
    std::unique_ptr<Model> B = in.size() > 1 ? load (in[1], srB) : nullptr;
    if (! A) { std::cerr << "can't read A\n"; return 1; }
    const String nA = in[0].getFileNameWithoutExtension();
    const double len = A->lengthSeconds();
    auto save = [&] (const String& tag, const AudioBuffer<float>& b) { writeWav (outDir.getChildFile (nA + " [" + tag + "].wav"), b, sr); };

    auto plain = render (*A, nullptr, sr, len + 0.3, 0, [] (VoiceSettings&, double) {});
    std::cout << nA << " (" << String (len, 2) << " s)\n";
    std::cout << "  plain:           audible until " << String (lastAudible (plain, sr), 2) << " s, click ratio " << String (clickiness (plain), 1)
              << ", centroid " << String (centroid (plain, sr), 0) << " Hz\n";

    auto slow = render (*A, nullptr, sr, len * 2 + 0.5, 0, [] (VoiceSettings& s, double) { s.speed = 0.5f; });
    save ("stretch x2 slower", slow);
    std::cout << "  speed 0.5:       audible until " << String (lastAudible (slow, sr), 2) << " s (expect ~" << String (len * 2, 1) << "), centroid "
              << String (centroid (slow, sr), 0) << " Hz (pitch kept)\n";

    auto fast = render (*A, nullptr, sr, len, 0, [] (VoiceSettings& s, double) { s.speed = 2.0f; });
    save ("stretch x2 faster", fast);
    std::cout << "  speed 2:         audible until " << String (lastAudible (fast, sr), 2) << " s (expect ~" << String (len / 2, 1) << ")\n";

    auto frozen = render (*A, nullptr, sr, 4.0, 0, [] (VoiceSettings& s, double) { s.posStart = 0.35f; s.freeze = true; });
    save ("freeze at 35%", frozen);
    std::cout << "  freeze @35%:     audible until " << String (lastAudible (frozen, sr), 2) << " s of 4, RMS first/last second "
              << String (frozen.getRMSLevel (0, 0, (int) sr), 3) << " / " << String (frozen.getRMSLevel (0, (int) (3 * sr), (int) sr), 3)
              << ", click ratio " << String (clickiness (frozen), 1) << "\n";

    auto looped = render (*A, nullptr, sr, 8.0, 0, [] (VoiceSettings& s, double) { s.loop = true; s.loopStart = 0.3f; s.loopEnd = 0.6f; s.loopFade = 0.4f; });
    save ("loop 30-60% xfade 40%", looped);
    auto loopedHard = render (*A, nullptr, sr, 8.0, 0, [] (VoiceSettings& s, double) { s.loop = true; s.loopStart = 0.3f; s.loopEnd = 0.6f; s.loopFade = 0.0f; });
    save ("loop 30-60% no xfade", loopedHard);
    std::cout << "  loop 30-60%:     audible until " << String (lastAudible (looped, sr), 2) << " s of 8, click ratio " << String (clickiness (looped), 1)
              << " (no crossfade: " << String (clickiness (loopedHard), 1) << ")\n";

    auto fUp = render (*A, nullptr, sr, len, 0, [] (VoiceSettings& s, double) { s.formantSemis = 6.0f; });
    auto fDn = render (*A, nullptr, sr, len, 0, [] (VoiceSettings& s, double) { s.formantSemis = -6.0f; });
    save ("formant +6", fUp); save ("formant -6", fDn);
    std::cout << "  formant -6/0/+6: centroid " << String (centroid (fDn, sr), 0) << " / " << String (centroid (plain, sr), 0) << " / "
              << String (centroid (fUp, sr), 0) << " Hz (should rise)\n";

    auto upPlain = render (*A, nullptr, sr, len, 7, [] (VoiceSettings&, double) {});
    auto upKeep = render (*A, nullptr, sr, len, 7, [] (VoiceSettings& s, double) { s.formantKeep = true; });
    save ("+7 st", upPlain); save ("+7 st formant preserved", upKeep);
    std::cout << "  +7 st:           centroid " << String (centroid (upPlain, sr), 0) << " Hz, with formant preserve "
              << String (centroid (upKeep, sr), 0) << " Hz (closer to the original " << String (centroid (plain, sr), 0) << ")\n";

    auto blurred = render (*A, nullptr, sr, len, 0, [] (VoiceSettings& s, double) { s.blurMs = 150.0f; });
    save ("blur 150ms", blurred);
    auto inh = render (*A, nullptr, sr, len, 0, [] (VoiceSettings& s, double) { s.inharm = 0.5f; });
    save ("inharmonicity +0.5", inh);

    if (B)
    {
        const String nB = in[1].getFileNameWithoutExtension();
        auto sweep = render (*A, B.get(), sr, jmax (len, B->lengthSeconds()) * 2.0, 0, [] (VoiceSettings& s, double pos)
        {
            s.loop = true; s.loopStart = 0.2f; s.loopEnd = 0.7f; s.loopFade = 0.4f;
            s.morph = (float) jlimit (0.0, 1.0, pos * 1.25 - 0.1);
        });
        writeWav (outDir.getChildFile (nA + " morph to " + nB + ".wav"), sweep, sr);
        auto half = render (*A, B.get(), sr, len, 0, [] (VoiceSettings& s, double) { s.morph = 0.5f; });
        auto onlyB = render (*A, B.get(), sr, len, 0, [] (VoiceSettings& s, double) { s.morph = 1.0f; });
        writeWav (outDir.getChildFile (nA + " morph 50% " + nB + ".wav"), half, sr);
        auto bUp = render (*A, B.get(), sr, len, 0, [] (VoiceSettings& s, double) { s.morph = 1.0f; s.tuneB = 12.0f; });
        const int rootB = (int) std::lround (hzToMidi (B->f0)) + 12;
        auto bRoot = render (*A, B.get(), sr, len, 0, [rootB] (VoiceSettings& s, double) { s.morph = 1.0f; s.rootOverrideB = rootB; });
        std::cout << "  B tuning: centroid B " << String (centroid (onlyB, sr), 0) << " Hz, B Tune +12 " << String (centroid (bUp, sr), 0)
                  << " Hz (x2 expected), B Root one octave up " << String (centroid (bRoot, sr), 0) << " Hz (x0.5 expected)" << std::endl;
        std::cout << "  morph -> " << nB << ": centroid A " << String (centroid (plain, sr), 0) << ", 50% " << String (centroid (half, sr), 0)
                  << ", 100% " << String (centroid (onlyB, sr), 0) << " Hz, click ratio of sweep " << String (clickiness (sweep), 1) << "\n";
    }
    return 0;
}
