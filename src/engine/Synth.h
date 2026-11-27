#pragma once
#include "Model.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <memory>
#include <cstdint>

namespace recast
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
    int   rootOverrideB = 0;      // 0 = use B's detected pitch
    float tuneB = 0.0f;           // semitones added to B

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

/** Bank of complex-rotator oscillators for one channel of one voice.

    Oscillator memory has three regions of maxSlots each:
      [0, S)            slot s of model A
      [S, 2S)           slot b of model B (morph target)
      [2S, 3S)          loop crossfade: partials of the loop-start side with no partner yet */
class SineBank
{
public:
    static constexpr int maxBlock = 32;

    void prepare (int maxSlots);
    void reset();

    struct Ctx
    {
        // Model A at block start / end (frame positions)
        double posStart = 0, posEnd = 0;
        double samplesPerFrame = 0;  // output samples per model frame (<= 0 when frozen)

        // Loop crossfade: blend towards the loop-start side (frames of model A)
        float  xfade = 0;            // 0..1 at block end, 0 = off
        double loopPosStart = 0, loopPosEnd = 0;
        const int16_t* loopMatch = nullptr;   // A slot -> loop-side slot or -1
        const int16_t* loopRev = nullptr;     // loop-side slot -> A slot or -1

        // Morph target
        const Model* modelB = nullptr;
        const ChannelModel* chB = nullptr;
        double posB = 0;             // frame position in B at block end
        float  morph = 0;
        double ratioScaleB = 1;      // B's root override + tuning

        // Pitch and tone
        double noteFreq = 440;       // Hz of ratio 1.0
        double outRate = 44100;
        int    partialLimit = 512;
        float  gain = 1;
        float  inharmB = 0;          // stretch coefficient
        float  blurCoef = 0;         // one-pole coefficient per block (0 = off)
        bool   formantOn = false;
        bool   formantKeep = false;  // sample the envelope at the sounding frequency
        float  formantFactor = 1;    // 2^(semitones/12)
        float  log2FormantFactor = 0;
        float  log2PitchRatio = 0;   // log2 (note frequency / f0), for formant preserve
    };

    /** Adds num (<= maxBlock) samples into out. */
    void render (const Model& a, const ChannelModel& cm, const Ctx&, float* out, int num) noexcept;

    /** The playhead jumped from the loop end to the loop start: move each oscillator to the
        slot whose partial it was carrying, so phases continue. */
    void loopWrap (const int16_t* loopRev, int numSlots) noexcept;

    int activeCount() const noexcept { return activeA; }

private:
    struct Region { int base; int active; };
    float slotTarget (int idx, float tgt, double ratio, double f0, const ChannelModel& envModel, int envFrame,
                      const Ctx&, double& wOut) noexcept;
    void startPhase (int idx, const ChannelModel& cm, int F, int fa, double ps, double w, int slot, double spf) noexcept;
    void finishRegion (int base, int K, int num, int& activeOut) noexcept;

    int capacity = 0, S = 0;
    int activeA = 0, activeB = 0, activeX = 0;
    juce::HeapBlock<float> mem;
    float *re = nullptr, *im = nullptr, *amp = nullptr, *cr = nullptr, *ci = nullptr, *damp = nullptr, *blurAmp = nullptr;
    int16_t harmA[512], harmB[512];          // best slot per harmonic number (morph)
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
        double timeNow = 0;          // model seconds at the first output sample
        double secondsPerSample = 0; // model seconds advanced per output sample (0 when frozen)
        double freqScale = 1;        // band frequencies multiplied by this (pitch follow x formant)
        float  gain = 1;
        // loop crossfade on model A
        float  xfade = 0;
        double loopTimeOffset = 0;   // the loop-side time is timeNow - loopTimeOffset
        // morph
        const Model* modelB = nullptr;
        float  morph = 0;
        double timeScaleB = 1;       // B time = A time * timeScaleB
        double freqScaleB = 1;       // band frequency scale for B
    };

    /** Adds num samples to outL / outR (outR may be null for mono models). */
    void render (const Model&, const Ctx&, float* outL, float* outR, int num) noexcept;

private:
    void synthFrame (const Model&, const Ctx&, double centreTime) noexcept;
    void binMagnitudes (const Model&, double time, double freqScale, float weight, bool accumulate) noexcept;

    double rate = 44100.0;
    int Ns = 1024, Hs = 512, order = 10;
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
    /** Mono / legato: move this voice to another note without restarting it (glides if Glide > 0). */
    void legato (int newNote) noexcept { note = newNote; targetSemis = newNote; }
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
    void buildLoopMatch (int c, int fEnd, int fStart, double tol) noexcept;

    const Model* A = nullptr;
    const Model* B = nullptr;
    SineBank sines[2];
    NoiseBank noise;
    juce::ADSR env;
    bool active = false, released = false, killed = false;
    int note = 60;
    float velGain = 1.0f;
    uint64_t order = 0;
    double t = 0.0;                // model time in A (seconds)
    double glideSemis = 0.0, targetSemis = 0.0;
    double transientPos = -1.0;    // sample index into the transient (at model rate), < 0 = off
    float killGain = 1.0f, killStep = 0.0f;
    double outRate = 44100.0;
    float tmp[2][SineBank::maxBlock];

    // Loop crossfade matching (per channel), cached for the current loop points.
    int16_t loopMatch[2][512], loopRev[2][512];
    int matchedEnd = -1, matchedStart = -1;
};

/** Offline helper: renders one note at the original pitch (or transposed) for tests. */
juce::AudioBuffer<float> renderNote (const Model&, double outRate, int numSamples,
                                     double semitones = 0.0, VoiceSettings s = {}, uint32_t seed = 1,
                                     const Model* morphTarget = nullptr);
}
