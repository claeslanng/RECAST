#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Parameters.h"
#include "Patch.h"
#include "RtShared.h"

namespace spectra
{
class SpectraProcessor : public juce::AudioProcessor,
                         private juce::Timer
{
public:
    SpectraProcessor();
    ~SpectraProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SPECTRA"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- sample loading (message thread)
    void loadSample (const juce::File& file);
    bool isLoading() const { return loadingJobs.load() > 0; }
    juce::String getLastError() const;
    std::shared_ptr<const Patch> getPatch() const { return patch.get(); }

    juce::AudioProcessorValueTreeState state;
    juce::MidiKeyboardState keyboardState;

private:
    void timerCallback() override;
    void startVoice (const Patch&, int note, float velocity);
    void stopVoice (int note);

    param::Refs p;
    RtShared<Patch> patch;
    juce::ThreadPool loaderPool { juce::ThreadPoolOptions{}.withThreadName ("SPECTRA loader").withNumberOfThreads (1) };
    std::atomic<int> loadingJobs { 0 };
    mutable std::mutex errorMutex;
    juce::String lastError;
    std::atomic<bool> audioRunning { false };

    // ---- M1 sampler voices (replaced by the resynthesis engine in M3)
    struct Voice
    {
        bool active = false;
        int note = -1;
        double pos = 0.0, rate = 1.0;
        float gain = 0.0f;
        juce::ADSR env;
        uint64_t age = 0;
    };
    static constexpr int numVoices = 16;
    Voice voices[numVoices];
    uint64_t voiceCounter = 0;
    const Patch* lastPatch = nullptr;
    float pitchBendSemis = 0.0f;
    double hostRate = 44100.0;
    juce::SmoothedValue<float> outGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectraProcessor)
};
}
