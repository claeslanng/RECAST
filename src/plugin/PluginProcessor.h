#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Parameters.h"
#include "Patch.h"
#include "RtShared.h"
#include "engine/Synth.h"
#include "engine/LoopFinder.h"
#include <array>

namespace recast
{
class RecastProcessor : public juce::AudioProcessor,
                         private juce::Timer
{
public:
    static constexpr int maxPolyphony = 16;
    static constexpr int voicePool = maxPolyphony + 4;   // extra voices for fading out stolen notes
    static constexpr int maxSlots = 512;

    RecastProcessor();
    ~RecastProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "RECAST"; }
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

    // ---- sample slots (message thread). Slot 0 = A, 1 = B (morph target).
    void loadSample (int slot, const juce::File& file);
    void clearSlot (int slot);
    bool isLoading (int slot) const { return loadingJobs[(size_t) slot].load() > 0; }
    juce::String getLastError() const;
    std::shared_ptr<const Patch> getPatch (int slot) const { return patches[(size_t) slot].get(); }
    uint64_t getPatchGeneration (int slot) const { return patches[(size_t) slot].generation(); }
    void swapSlots();               // A <-> B (root overrides swap too); playing notes keep sounding

    // ---- loops (message thread)
    bool findLoop();                // picks the best-matching loop points in sample A and turns Loop on
    /** Loop points actually played (after Loop Snap), as fractions of sample A. */
    std::atomic<float> effLoopStart { 0.3f }, effLoopEnd { 0.8f };

    // ---- undo / redo (message thread): settings and samples
    void recordUndoPoint (bool userAction);   // called by the editor; records if something changed
    bool canUndo() const { return undoPos > 0; }
    bool canRedo() const { return undoPos + 1 < (int) history.size(); }
    void undo();
    void redo();

    // ---- presets (message thread)
    static juce::StringArray getFactoryPresetNames();
    void applyFactoryPreset (int index);
    bool savePreset (const juce::File&);
    bool loadPreset (const juce::File&);
    static juce::File getPresetFolder();
    juce::String getPresetName() const;
    static juce::Array<juce::File> getUserPresets();
    void stepPreset (int delta);   // previous / next across factory and user presets

    // ---- for the UI: model time (seconds) of each sounding voice, < 0 when idle.
    std::array<std::atomic<float>, voicePool> voiceTimes;
    std::atomic<float> cpuLoad { 0.0f };   // fraction of the block duration spent rendering
    std::atomic<int> uiWidth { 0 };         // last editor width (saved with the project)

    juce::AudioProcessorValueTreeState state;
    juce::MidiKeyboardState keyboardState;

private:
    void timerCallback() override;
    void noteOn (int note, float velocity, const Patch* a, const Patch* b, const VoiceSettings&);
    void noteOff (int note);
    VoiceSettings readSettings() const;

    param::Refs p;
    std::array<RtShared<Patch>, 2> patches;
    juce::ThreadPool loaderPool { juce::ThreadPoolOptions{}.withThreadName ("RECAST analysis").withNumberOfThreads (1) };
    std::array<std::atomic<int>, 2> loadingJobs {};
    mutable std::mutex errorMutex;
    juce::String lastError;
    std::atomic<bool> audioRunning { false };
    juce::String presetName { "Init" };
    int presetIndex = 0;   // into factory + user list, -1 = unknown
    void publishPatch (int slot, const juce::String& name, const juce::String& path, std::unique_ptr<Model>,
                       std::shared_ptr<const juce::MemoryBlock> stored = nullptr);
    void setParam (const char* id, float value);
    void updateLoopSnap();

    struct Snapshot { juce::ValueTree params; std::shared_ptr<const Patch> a, b; juce::String preset; };
    std::vector<Snapshot> history;
    int undoPos = -1;
    bool restoring = false;
    void restore (const Snapshot&);

    std::unique_ptr<LoopFinder> loopFinder;
    std::shared_ptr<const Patch> loopFinderPatch;
    float snapKeyStart = -1.0f, snapKeyEnd = -1.0f;
    bool snapKeyOn = false;
    const Patch* snapKeyPatch = nullptr;

    // ---- voices (audio thread only)
    std::array<Voice, voicePool> voices;
    std::array<bool, 128> sustained {};
    bool sustainPedal = false;
    uint64_t noteCounter = 0;
    uint32_t seedCounter = 1;
    double lastNoteSemis = -1.0;
    float pitchBendNorm = 0.0f;           // -1..1
    // Mono mode: held keys in press order (last = sounding), and the voice playing them.
    int heldNotes[128] {};
    int numHeld = 0;
    Voice* monoVoice = nullptr;
    bool lastMono = false;
    void monoNoteOn (int note, float velocity, const Patch* a, const Patch* b, const VoiceSettings&);
    void monoNoteOff (int note);
    const Patch* lastA = nullptr;
    const Patch* lastB = nullptr;
    double hostRate = 44100.0;
    juce::SmoothedValue<float> outGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RecastProcessor)
};
}
