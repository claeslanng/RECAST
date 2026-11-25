#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "engine/Analysis.h"

namespace spectra
{
using namespace juce;

SpectraProcessor::SpectraProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "SPECTRA", param::createLayout()),
      p (state)
{
    for (auto& t : voiceTimes) t.store (-1.0f);
    startTimerHz (10);
}

SpectraProcessor::~SpectraProcessor()
{
    stopTimer();
    loaderPool.removeAllJobs (true, 30000);
}

bool SpectraProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    return out == AudioChannelSet::stereo() || out == AudioChannelSet::mono();
}

void SpectraProcessor::prepareToPlay (double sampleRate, int)
{
    hostRate = sampleRate;
    for (auto& v : voices) v.prepare (sampleRate, maxSlots);
    outGain.reset (sampleRate, 0.02);
    outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (p.gain->load()));
    sustained.fill (false);
    sustainPedal = false;
    keyboardState.reset();
    audioRunning = true;
}

void SpectraProcessor::releaseResources()
{
    audioRunning = false;
}

// ------------------------------------------------------------------ loading
void SpectraProcessor::loadSample (int slot, const File& file)
{
    slot = jlimit (0, 1, slot);
    ++loadingJobs[(size_t) slot];
    loaderPool.addJob ([this, slot, file]
    {
        String error;
        AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (file));
        if (reader == nullptr)
            error = "Can't read " + file.getFileName() + " (use WAV, AIFF or FLAC).";
        else if (reader->lengthInSamples < 2048)
            error = file.getFileName() + " is too short.";
        else if (reader->lengthInSamples > (int64) (reader->sampleRate * 60))
            error = file.getFileName() + " is longer than 60 seconds.";

        if (error.isEmpty())
        {
            const int chans = jmin (2, (int) reader->numChannels);
            AudioBuffer<float> audio (chans, (int) reader->lengthInSamples);
            reader->read (&audio, 0, audio.getNumSamples(), 0, true, chans > 1);

            // A "stereo" file with identical channels is analysed once.
            int useChans = chans;
            if (chans == 2)
            {
                bool same = true;
                const float* l = audio.getReadPointer (0);
                const float* r = audio.getReadPointer (1);
                for (int i = 0; i < audio.getNumSamples() && same; ++i) same = l[i] == r[i];
                if (same) useChans = 1;
            }

            auto model = analyse (audio.getArrayOfReadPointers(), useChans, audio.getNumSamples(), reader->sampleRate);
            if (model == nullptr)
                error = "Analysis of " + file.getFileName() + " failed.";
            else
            {
                auto np = std::make_shared<Patch>();
                np->name = file.getFileNameWithoutExtension();
                np->path = file.getFullPathName();
                np->model = std::shared_ptr<const Model> (std::move (model));
                patches[(size_t) slot].publish (std::move (np));
            }
        }
        {
            std::lock_guard<std::mutex> lock (errorMutex);
            lastError = error;
        }
        --loadingJobs[(size_t) slot];
    });
}

void SpectraProcessor::clearSlot (int slot)
{
    patches[(size_t) jlimit (0, 1, slot)].publish (nullptr);
}

String SpectraProcessor::getLastError() const
{
    std::lock_guard<std::mutex> lock (errorMutex);
    return lastError;
}

void SpectraProcessor::timerCallback()
{
    for (auto& pt : patches) pt.collectGarbage (! audioRunning.load());
}

// ------------------------------------------------------------------ voices
VoiceSettings SpectraProcessor::readSettings() const
{
    VoiceSettings s;
    s.outRate = hostRate;
    s.posStart = p.posStart->load();
    s.speed = p.speed->load();
    s.freeze = p.freeze->load() > 0.5f;
    s.loop = p.loop->load() > 0.5f;
    s.loopStart = p.loopStart->load();
    s.loopEnd = p.loopEnd->load();
    s.loopFade = p.loopFade->load();
    const float bal = p.balance->load();
    s.harmGain = jmin (1.0f, 1.0f - bal);
    s.noiseGain = jmin (1.0f, 1.0f + bal);
    const int q = jlimit (0, 3, (int) p.quality->load());
    s.partialLimit = jmin ((int) p.partials->load(), param::qualityPartials[q]);
    s.inharm = p.inharm->load();
    s.formantSemis = p.formant->load();
    s.formantKeep = p.formantKeep->load() > 0.5f;
    s.blurMs = p.blur->load();
    s.noiseFollowsPitch = p.noisePitch->load() > 0.5f;
    s.morph = p.morph->load();
    s.attack = p.attack->load() * 0.001f;
    s.decay = p.decay->load() * 0.001f;
    s.sustain = p.sustain->load();
    s.release = p.release->load() * 0.001f;
    s.velSens = p.velSens->load();
    s.transient = p.transient->load();
    s.rootOverride = (int) p.root->load();
    s.glideMs = p.glide->load();
    s.bendSemis = pitchBendNorm * p.bendRange->load();
    return s;
}

void SpectraProcessor::noteOn (int note, float velocity, const Patch* a, const Patch* b, const VoiceSettings& s)
{
    if (a == nullptr || velocity <= 0.0f) return;
    sustained[(size_t) note] = false;

    // Enforce the polyphony limit by fading out the oldest note (released notes first).
    int live = 0;
    Voice* steal = nullptr;
    for (auto& v : voices)
    {
        if (! v.isActive() || v.isKilled()) continue;
        ++live;
        if (steal == nullptr || (v.isReleased() && ! steal->isReleased())
            || (v.isReleased() == steal->isReleased() && v.getOrder() < steal->getOrder()))
            steal = &v;
    }
    if (live >= maxPolyphony && steal != nullptr)
        steal->kill();

    Voice* target = nullptr;
    for (auto& v : voices)
        if (! v.isActive()) { target = &v; break; }
    if (target == nullptr)   // every voice busy fading: take the oldest
    {
        for (auto& v : voices)
            if (target == nullptr || v.getOrder() < target->getOrder()) target = &v;
    }

    const double glideFrom = s.glideMs > 0.0f ? lastNoteSemis : -1.0;
    target->start (a->model.get(), b != nullptr ? b->model.get() : nullptr, note, velocity, s,
                   glideFrom, ++noteCounter, seedCounter++);
    lastNoteSemis = note;
}

void SpectraProcessor::noteOff (int note)
{
    if (sustainPedal) { sustained[(size_t) note] = true; return; }
    for (auto& v : voices)
        if (v.isActive() && ! v.isReleased() && v.getNote() == note)
            v.release();
}

void SpectraProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const auto startTicks = Time::getHighResolutionTicks();
    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    keyboardState.processNextMidiBuffer (midi, 0, numSamples, true);

    const Patch* pa = patches[0].beginBlock();
    const Patch* pb = patches[1].beginBlock();
    if (pa != lastA || pb != lastB)
    {
        // The old models are only guaranteed alive until this block ends: stop their voices now.
        for (auto& v : voices) v.stop();
        lastA = pa; lastB = pb;
    }

    VoiceSettings s = readSettings();
    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    float scratchR[512];

    auto render = [&] (int start, int end)
    {
        while (start < end)
        {
            const int n = jmin (end - start, 512);
            float* r = R != nullptr ? R + start : scratchR;
            if (R == nullptr) std::fill (scratchR, scratchR + n, 0.0f);
            for (auto& v : voices)
                if (v.isActive()) v.render (L + start, r, n, s);
            if (R == nullptr)   // mono output: average the two sides
                for (int i = 0; i < n; ++i) L[start + i] = 0.5f * (L[start + i] + scratchR[i]);
            start += n;
        }
    };

    int pos = 0;
    for (const auto meta : midi)
    {
        const int t = jlimit (0, numSamples, meta.samplePosition);
        render (pos, t);
        pos = t;
        const auto m = meta.getMessage();
        if (m.isNoteOn())
            noteOn (m.getNoteNumber(), m.getFloatVelocity(), pa, pb, s);
        else if (m.isNoteOff())
            noteOff (m.getNoteNumber());
        else if (m.isPitchWheel())
        {
            pitchBendNorm = (float) jlimit (-1.0, 1.0, (m.getPitchWheelValue() - 8192) / 8191.0);
            s.bendSemis = pitchBendNorm * p.bendRange->load();
        }
        else if (m.isSustainPedalOn())
            sustainPedal = true;
        else if (m.isSustainPedalOff())
        {
            sustainPedal = false;
            for (int nn = 0; nn < 128; ++nn)
                if (sustained[(size_t) nn]) { sustained[(size_t) nn] = false; noteOff (nn); }
        }
        else if (m.isAllNotesOff())
            for (auto& v : voices) v.release();
        else if (m.isAllSoundOff())
            for (auto& v : voices) v.stop();
    }
    render (pos, numSamples);

    outGain.setTargetValue (Decibels::decibelsToGain (p.gain->load()));
    for (int i = 0; i < numSamples; ++i)
    {
        const float g = outGain.getNextValue();
        L[i] *= g;
        if (R != nullptr) R[i] *= g;
    }

    for (size_t i = 0; i < voices.size(); ++i)
        voiceTimes[i].store (voices[i].isActive() ? (float) voices[i].modelTime() : -1.0f, std::memory_order_relaxed);

    patches[0].endBlock();
    patches[1].endBlock();

    const double secs = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - startTicks);
    const float load = (float) (secs / (numSamples / hostRate));
    cpuLoad.store (cpuLoad.load() * 0.9f + load * 0.1f, std::memory_order_relaxed);
}

// ------------------------------------------------------------------ state
void SpectraProcessor::getStateInformation (MemoryBlock& dest)
{
    auto xml = state.copyState().createXml();
    if (uiWidth.load() > 0) xml->setAttribute ("uiWidth", uiWidth.load());
    for (int slot = 0; slot < 2; ++slot)
        if (auto pt = patches[(size_t) slot].get())
            xml->setAttribute (slot == 0 ? "sampleA" : "sampleB", pt->path);
    copyXmlToBinary (*xml, dest);
}

void SpectraProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType()))
        return;
    const String paths[2] = { xml->getStringAttribute ("sampleA"), xml->getStringAttribute ("sampleB") };
    if (xml->hasAttribute ("uiWidth")) uiWidth.store (xml->getIntAttribute ("uiWidth"));
    xml->removeAttribute ("uiWidth");
    xml->removeAttribute ("sampleA");
    xml->removeAttribute ("sampleB");
    state.replaceState (ValueTree::fromXml (*xml));
    for (int slot = 0; slot < 2; ++slot)
        if (paths[slot].isNotEmpty() && File (paths[slot]).existsAsFile())
            loadSample (slot, File (paths[slot]));
}

AudioProcessorEditor* SpectraProcessor::createEditor() { return new SpectraEditor (*this); }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new spectra::SpectraProcessor(); }
