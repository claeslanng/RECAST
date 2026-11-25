#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace spectra
{
using namespace juce;

SpectraProcessor::SpectraProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "SPECTRA", param::createLayout()),
      p (state)
{
    startTimerHz (10);
}

SpectraProcessor::~SpectraProcessor()
{
    stopTimer();
    loaderPool.removeAllJobs (true, 10000);
}

bool SpectraProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    return out == AudioChannelSet::stereo() || out == AudioChannelSet::mono();
}

void SpectraProcessor::prepareToPlay (double sampleRate, int)
{
    hostRate = sampleRate;
    for (auto& v : voices) { v.active = false; v.env.setSampleRate (sampleRate); v.env.reset(); }
    outGain.reset (sampleRate, 0.02);
    outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (p.gain->load()));
    keyboardState.reset();
    audioRunning = true;
}

void SpectraProcessor::releaseResources()
{
    audioRunning = false;
}

// ------------------------------------------------------------------ loading
void SpectraProcessor::loadSample (const File& file)
{
    ++loadingJobs;
    loaderPool.addJob ([this, file]
    {
        AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (file));
        String error;
        if (reader == nullptr)
            error = "Can't read " + file.getFileName() + " (use WAV, AIFF or FLAC).";
        else if (reader->lengthInSamples < 64)
            error = file.getFileName() + " is empty.";
        else if (reader->lengthInSamples > (int64) reader->sampleRate * 60)
            error = file.getFileName() + " is longer than 60 seconds.";

        if (error.isEmpty())
        {
            auto np = std::make_shared<Patch>();
            np->name = file.getFileNameWithoutExtension();
            np->path = file.getFullPathName();
            np->sampleRate = reader->sampleRate;
            const int chans = jmin (2, (int) reader->numChannels);
            np->audio.setSize (chans, (int) reader->lengthInSamples);
            reader->read (&np->audio, 0, (int) reader->lengthInSamples, 0, true, chans > 1);

            const int ch = louderChannel (np->audio.getArrayOfReadPointers(), chans, np->audio.getNumSamples());
            np->pitch = detectPitch (np->audio.getReadPointer (ch), np->audio.getNumSamples(), np->sampleRate);
            patch.publish (std::move (np));
        }

        {
            std::lock_guard<std::mutex> lock (errorMutex);
            lastError = error;
        }
        --loadingJobs;
    });
}

String SpectraProcessor::getLastError() const
{
    std::lock_guard<std::mutex> lock (errorMutex);
    return lastError;
}

void SpectraProcessor::timerCallback()
{
    patch.collectGarbage (! audioRunning.load());
}

// ------------------------------------------------------------------ audio
void SpectraProcessor::startVoice (const Patch& pt, int note, float velocity)
{
    // Pick a free voice, otherwise steal the oldest.
    Voice* v = nullptr;
    for (auto& cand : voices)
        if (! cand.active) { v = &cand; break; }
    if (v == nullptr)
    {
        v = &voices[0];
        for (auto& cand : voices)
            if (cand.age < v->age) v = &cand;
    }

    const int rootOverride = (int) p.root->load();
    const double rootMidi = rootOverride > 0 ? (double) rootOverride : pt.rootMidi();

    v->active = true;
    v->note = note;
    v->pos = 0.0;
    v->rate = pt.sampleRate / hostRate * std::pow (2.0, (note - rootMidi) / 12.0);
    const float vs = p.velSens->load();
    v->gain = (1.0f - vs) + vs * velocity * velocity;
    v->age = ++voiceCounter;
    v->env.setParameters ({ p.attack->load() * 0.001f, p.decay->load() * 0.001f,
                            p.sustain->load(), p.release->load() * 0.001f });
    v->env.reset();
    v->env.noteOn();
}

void SpectraProcessor::stopVoice (int note)
{
    for (auto& v : voices)
        if (v.active && v.note == note && v.env.isActive())
            v.env.noteOff();
}

void SpectraProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    keyboardState.processNextMidiBuffer (midi, 0, numSamples, true);

    const Patch* pt = patch.beginBlock();
    if (pt != lastPatch)
    {
        for (auto& v : voices) v.active = false;   // new sample: drop old voices
        lastPatch = pt;
    }

    outGain.setTargetValue (Decibels::decibelsToGain (p.gain->load()));
    float* outL = buffer.getWritePointer (0);
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;

    auto render = [&] (int start, int end)
    {
        if (pt == nullptr) return;
        const int chans = pt->audio.getNumChannels();
        const int len = pt->audio.getNumSamples();
        const float* srcL = pt->audio.getReadPointer (0);
        const float* srcR = pt->audio.getReadPointer (chans > 1 ? 1 : 0);
        const double bend = std::pow (2.0, pitchBendSemis / 12.0);

        for (auto& v : voices)
        {
            if (! v.active) continue;
            const double step = v.rate * bend;
            for (int i = start; i < end; ++i)
            {
                const int i0 = (int) v.pos;
                if (i0 + 1 >= len || ! v.env.isActive()) { v.active = false; break; }
                const float fr = (float) (v.pos - i0);
                const float g = v.gain * v.env.getNextSample();
                outL[i] += g * (srcL[i0] + fr * (srcL[i0 + 1] - srcL[i0]));
                if (outR != nullptr)
                    outR[i] += g * (srcR[i0] + fr * (srcR[i0 + 1] - srcR[i0]));
                v.pos += step;
            }
        }
    };

    int pos = 0;
    for (const auto meta : midi)
    {
        const int t = jlimit (0, numSamples, meta.samplePosition);
        render (pos, t);
        pos = t;
        const auto m = meta.getMessage();
        if (m.isNoteOn() && pt != nullptr)  startVoice (*pt, m.getNoteNumber(), m.getFloatVelocity());
        else if (m.isNoteOff())             stopVoice (m.getNoteNumber());
        else if (m.isPitchWheel())          pitchBendSemis = (float) ((m.getPitchWheelValue() - 8192) / 8192.0 * p.bendRange->load());
        else if (m.isAllNotesOff() || m.isAllSoundOff())
            for (auto& v : voices) v.active = false;
    }
    render (pos, numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const float g = outGain.getNextValue();
        outL[i] *= g;
        if (outR != nullptr) outR[i] *= g;
    }
    patch.endBlock();
}

// ------------------------------------------------------------------ state
void SpectraProcessor::getStateInformation (MemoryBlock& dest)
{
    auto xml = state.copyState().createXml();
    if (auto pt = patch.get())
        xml->setAttribute ("samplePath", pt->path);
    copyXmlToBinary (*xml, dest);
}

void SpectraProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType()))
        return;
    const String path = xml->getStringAttribute ("samplePath");
    xml->removeAttribute ("samplePath");
    state.replaceState (ValueTree::fromXml (*xml));
    if (path.isNotEmpty() && File (path).existsAsFile())
        loadSample (File (path));
}

AudioProcessorEditor* SpectraProcessor::createEditor() { return new SpectraEditor (*this); }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new spectra::SpectraProcessor(); }
