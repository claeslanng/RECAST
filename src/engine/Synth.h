#pragma once
#include "Model.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <memory>
#include <cstdint>

namespace spectra
{
/** Everything a voice needs from the parameters, sampled once per audio block. */
struct VoiceSettings
{
    double outRate = 44100.0;

    // Playback
    float posStart = 0.0f;        // 0..1 of the sample length
    float speed = 1.0f;           // time stretch factor (pitch unchanged)
    bool  freeze = false;
    bool  loop = false;
    float loopStart = 0.3f, loopEnd = 0.8f, loopFade = 0.3f;   // fractions; fade = fraction of loop length

    // Tone
    float harmGain = 1.0f, noiseGain = 1.0f;
    int   partialLimit = 512;
    float inharm = 0.0f;          // -1..1
    float formantSemis = 0.0f;
    bool  formantKeep = false;
    float blurMs = 0.0f;
    bool  noiseFollowsPitch = false;
    float morph = 0.0f;           // 0 = A, 1 = B

    // Amp
    float attack = 0.001f, decay = 0.5f, sustain = 1.0f, release = 0.15f;   // seconds / level
    float velSens = 0.7f;
    float transient = 1.0f;

    // Pitch
    int   rootOverride = 0;       // 0 = use the detected pitch
    float glideMs = 0.0f;
    float bendSemis = 0.0f;
};

/** Sin/cos lookup used for oscillator rotation steps. */
struct SinCosTable
{
    static constexpr int size = 4096;            // entries over [0, pi]
    float s[size + 2], c[size + 2];
    SinCosTable();
    void get (double w, float& sw, float& cw) const noexcept;   // w in [0, pi]
    static const SinCosTable& instance();
};

/** Bank of complex-rotator oscillators for one channel, processed with SSE. */
class SineBank
{
public:
    static constexpr int maxBlock = 32;

    void prepare (int maxSlots);
    void reset();

    struct Ctx
    {
        double posStart, posEnd;     // model frame positions at block start / end
        double noteFreq;             // Hz of ratio 1.0
        double outRate;
        double samplesPerFrame;      // output samples per model frame (<= 0 when frozen)
        int    partialLimit;
        float  gain;
        float  inharmB;              // stretch coefficient
        float  blurCoef;             // one-pole coefficient per block (0 = off)
        const float* formantGain;    // optional per-slot gain (size numSlots), may be null
    };

    /** Adds num (<= maxBlock) samples into out. */
    void render (const Model&, const ChannelModel&, const Ctx&, float* out, int num) noexcept;

    int activeCount() const noexcept { return active; }

private:
    int capacity = 0, active = 0;
    juce::HeapBlock<float> mem;
    float *re = nullptr, *im = nullptr, *amp = nullptr, *cr = nullptr, *ci = nullptr, *damp = nullptr, *blurAmp = nullptr;
    void (*kernel) (float*, float*, const float*, const float*, const float*, const float*, int, int, float*) = nullptr;
};

/** Streaming shaped-noise generator (random-phase FFT overlap-add), stereo-aware. */
class NoiseBank
{
public:
    void prepare (double outRate);
    void reset (uint32_t seed);

    struct Ctx
    {
        double timeNow;           // model seconds at the first output sample
        double secondsPerSample;  // model seconds advanced per output sample (0 when frozen)
        double pitchRatio;        // > 0: scale band frequencies (noise follows pitch)
        float  gain;
    };

    /** Adds num samples to outL / outR (outR may be null for mono models). */
    void render (const Model&, const Ctx&, float* outL, float* outR, int num) noexcept;

private:
    void synthFrame (const Model&, double centreTime, double pitchRatio) noexcept;

    double rate = 44100.0;
    int Ns = 1024, Hs = 256, order = 10;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, acc[2], ready[2], buf, mag[2], specL, specRv, coh;
    int readyPos = 0, readyLen = 0;
    bool primed = false;
    uint32_t rng = 1;
    double scale = 1.0;
    float lastGain = 0.0f;
};

/** One playing note: sines (one bank per channel) + noise + transient + envelope. */
class Voice
{
public:
    void prepare (double outRate, int maxSlots);

    void start (const Model* a, const Model* b, int note, float velocity, const VoiceSettings&,
                double glideFromSemis, uint64_t order, uint32_t seed);
    void release() noexcept;
    void kill() noexcept;          // fast 5 ms fade, used for voice stealing
    void stop() noexcept { active = false; }   // immediate (e.g. when the model is replaced)
    bool isActive() const noexcept { return active; }
    bool isReleased() const noexcept { return released; }
    bool isKilled() const noexcept { return killed; }
    int  getNote() const noexcept { return note; }
    uint64_t getOrder() const noexcept { return order; }
    double currentSemis() const noexcept { return glideSemis; }
    double modelTime() const noexcept { return t; }

    /** Adds num samples into L and R. */
    void render (float* L, float* R, int num, const VoiceSettings&) noexcept;

private:
    void renderChunk (float* L, float* R, int num, const VoiceSettings&) noexcept;

    const Model* A = nullptr;
    const Model* B = nullptr;
    SineBank sines[2];
    NoiseBank noise;
    juce::ADSR env;
    bool active = false, released = false, killed = false;
    int note = 60;
    float velGain = 1.0f;
    uint64_t order = 0;
    double t = 0.0;                // model time (seconds)
    double glideSemis = 0.0, targetSemis = 0.0;
    double transientPos = -1.0;    // sample index into the transient (at model rate), < 0 = off
    float killGain = 1.0f, killStep = 0.0f;
    double outRate = 44100.0;
    float tmp[2][SineBank::maxBlock];
};

/** Offline helper: renders one note at the original pitch (or transposed) for tests. */
juce::AudioBuffer<float> renderNote (const Model&, double outRate, int numSamples,
                                     double semitones = 0.0, VoiceSettings s = {}, uint32_t seed = 1);
}
