#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "engine/Analysis.h"
#include "engine/Serialization.h"

namespace recast
{
using namespace juce;

RecastProcessor::RecastProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "RECAST", param::createLayout()),
      p (state)
{
    for (auto& t : voiceTimes) t.store (-1.0f);
    startTimerHz (20);
}

RecastProcessor::~RecastProcessor()
{
    stopTimer();
    loaderPool.removeAllJobs (true, 30000);
}

bool RecastProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    return out == AudioChannelSet::stereo() || out == AudioChannelSet::mono();
}

void RecastProcessor::prepareToPlay (double sampleRate, int)
{
    hostRate = sampleRate;
    for (auto& v : voices) v.prepare (sampleRate, maxSlots);
    outGain.reset (sampleRate, 0.02);
    outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (p.gain->load()));
    sustained.fill (false);
    sustainPedal = false;
    numHeld = 0;
    monoVoice = nullptr;
    keyboardState.reset();
    audioRunning = true;
}

void RecastProcessor::releaseResources()
{
    audioRunning = false;
}

// ------------------------------------------------------------------ loading
void RecastProcessor::loadSample (int slot, const File& file)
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
                publishPatch (slot, file.getFileNameWithoutExtension(), file.getFullPathName(), std::move (model));
        }
        {
            std::lock_guard<std::mutex> lock (errorMutex);
            lastError = error;
        }
        --loadingJobs[(size_t) slot];
    });
}

void RecastProcessor::publishPatch (int slot, const String& name, const String& path, std::unique_ptr<Model> model,
                                     std::shared_ptr<const MemoryBlock> stored)
{
    auto np = std::make_shared<Patch>();
    np->name = name;
    np->path = path;
    if (stored == nullptr) stored = std::make_shared<MemoryBlock> (serialiseModel (*model));
    np->stored = std::move (stored);
    np->model = std::shared_ptr<const Model> (std::move (model));
    patches[(size_t) jlimit (0, 1, slot)].publish (std::move (np));
}

void RecastProcessor::clearSlot (int slot)
{
    patches[(size_t) jlimit (0, 1, slot)].publish (nullptr);
}

String RecastProcessor::getLastError() const
{
    std::lock_guard<std::mutex> lock (errorMutex);
    return lastError;
}

void RecastProcessor::timerCallback()
{
    for (auto& pt : patches) pt.collectGarbage (! audioRunning.load());
    updateLoopSnap();
}

void RecastProcessor::swapSlots()
{
    auto a = patches[0].get(), b = patches[1].get();
    patches[0].publish (b);
    patches[1].publish (a);
    // The root note override belongs to the sound, so it moves with it.
    const float rootA = p.root->load(), rootB = p.rootB->load();
    setParam (param::root, rootB);
    setParam (param::rootB, rootA);
}

// ------------------------------------------------------------------ loops
void RecastProcessor::updateLoopSnap()
{
    auto pt = patches[0].get();
    const bool on = p.loopSnap->load() > 0.5f;
    const float ls = p.loopStart->load(), le = p.loopEnd->load();
    if (pt.get() == snapKeyPatch && ls == snapKeyStart && le == snapKeyEnd && on == snapKeyOn)
        return;
    snapKeyPatch = pt.get(); snapKeyStart = ls; snapKeyEnd = le; snapKeyOn = on;
    if (pt == nullptr || ! on)
    {
        effLoopStart.store (jmin (ls, le));
        effLoopEnd.store (jmax (ls, le));
        return;
    }
    if (loopFinderPatch != pt)
    {
        loopFinder = std::make_unique<LoopFinder> (*pt->model);
        loopFinderPatch = pt;
    }
    const auto snapped = loopFinder->snap (ls, le);
    effLoopStart.store ((float) snapped.start);
    effLoopEnd.store ((float) snapped.end);
}

bool RecastProcessor::findLoop()
{
    auto pt = patches[0].get();
    if (pt == nullptr) return false;
    if (loopFinderPatch != pt)
    {
        loopFinder = std::make_unique<LoopFinder> (*pt->model);
        loopFinderPatch = pt;
    }
    const auto best = loopFinder->findBest();
    setParam (param::loopStart, (float) best.start);
    setParam (param::loopEnd, (float) best.end);
    if (p.loopFade->load() < 0.15f) setParam (param::loopFade, 0.3f);
    setParam (param::loop, 1.0f);
    updateLoopSnap();
    return true;
}

// ------------------------------------------------------------------ undo / redo
void RecastProcessor::recordUndoPoint (bool userAction)
{
    if (restoring) return;
    Snapshot snap { state.copyState(), patches[0].get(), patches[1].get(), getPresetName() };
    if (undoPos >= 0)
    {
        const auto& cur = history[(size_t) undoPos];
        const bool sameSamples = cur.a == snap.a && cur.b == snap.b;
        const bool sameParams = cur.params.isEquivalentTo (snap.params);
        if (sameSamples && sameParams) return;
        // Parameter-only changes count when the user made them (not host automation).
        if (sameSamples && ! userAction)
        {
            history[(size_t) undoPos].params = snap.params;   // follow automation silently
            return;
        }
    }
    history.resize ((size_t) (undoPos + 1));
    history.push_back (std::move (snap));
    if (history.size() > 100) history.erase (history.begin());
    undoPos = (int) history.size() - 1;
}

void RecastProcessor::restore (const Snapshot& snap)
{
    restoring = true;
    state.replaceState (snap.params.createCopy());
    if (patches[0].get() != snap.a) patches[0].publish (snap.a);
    if (patches[1].get() != snap.b) patches[1].publish (snap.b);
    {
        std::lock_guard<std::mutex> lock (errorMutex);
        presetName = snap.preset;
    }
    restoring = false;
}

void RecastProcessor::undo()
{
    if (! canUndo()) return;
    restore (history[(size_t) --undoPos]);
}

void RecastProcessor::redo()
{
    if (! canRedo()) return;
    restore (history[(size_t) ++undoPos]);
}

// ------------------------------------------------------------------ voices
VoiceSettings RecastProcessor::readSettings() const
{
    VoiceSettings s;
    s.outRate = hostRate;
    s.posStart = p.posStart->load();
    s.speed = p.speed->load();
    s.freeze = p.freeze->load() > 0.5f;
    s.loop = p.loop->load() > 0.5f;
    s.loopStart = effLoopStart.load();   // after Loop Snap
    s.loopEnd = effLoopEnd.load();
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
    s.rootOverrideB = (int) p.rootB->load();
    s.tuneB = p.tuneB->load();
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

void RecastProcessor::noteOn (int note, float velocity, const Patch* a, const Patch* b, const VoiceSettings& s)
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

void RecastProcessor::monoNoteOn (int note, float velocity, const Patch* a, const Patch* b, const VoiceSettings& s)
{
    if (a == nullptr || velocity <= 0.0f) return;
    // Last-note priority: move the note to the top of the held stack.
    int w = 0;
    for (int i = 0; i < numHeld; ++i) if (heldNotes[i] != note) heldNotes[w++] = heldNotes[i];
    numHeld = w;
    if (numHeld < 128) heldNotes[numHeld++] = note;
    sustained[(size_t) note] = false;

    if (monoVoice != nullptr && monoVoice->isActive() && ! monoVoice->isReleased() && ! monoVoice->isKilled())
    {
        monoVoice->legato (note);   // legato: no new attack, glides if Glide > 0
        lastNoteSemis = note;
        return;
    }
    for (auto& v : voices)
        if (v.isActive() && ! v.isKilled()) v.kill();
    Voice* target = nullptr;
    for (auto& v : voices)
        if (! v.isActive()) { target = &v; break; }
    if (target == nullptr) target = &voices[0];
    const double glideFrom = s.glideMs > 0.0f ? lastNoteSemis : -1.0;
    target->start (a->model.get(), b != nullptr ? b->model.get() : nullptr, note, velocity, s,
                   glideFrom, ++noteCounter, seedCounter++);
    monoVoice = target;
    lastNoteSemis = note;
}

void RecastProcessor::monoNoteOff (int note)
{
    int w = 0;
    for (int i = 0; i < numHeld; ++i) if (heldNotes[i] != note) heldNotes[w++] = heldNotes[i];
    numHeld = w;
    if (monoVoice == nullptr || ! monoVoice->isActive() || monoVoice->getNote() != note) return;
    if (numHeld > 0)
    {
        monoVoice->legato (heldNotes[numHeld - 1]);   // fall back to the previous held key
        lastNoteSemis = heldNotes[numHeld - 1];
    }
    else if (sustainPedal)
        sustained[(size_t) note] = true;
    else
        monoVoice->release();
}

void RecastProcessor::noteOff (int note)
{
    if (p.voiceMode->load() > 0.5f) { monoNoteOff (note); return; }
    if (sustainPedal) { sustained[(size_t) note] = true; return; }
    for (auto& v : voices)
        if (v.isActive() && ! v.isReleased() && v.getNote() == note)
            v.release();
}

void RecastProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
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
        // A <-> B swap is the exception: both models are still loaded, so playing notes continue.
        const bool swapped = pa == lastB && pb == lastA;
        if (! swapped)
            for (auto& v : voices) v.stop();
        lastA = pa; lastB = pb;
    }

    const bool mono = p.voiceMode->load() > 0.5f;
    if (mono != lastMono)
    {
        for (auto& v : voices) if (v.isActive()) v.release();
        numHeld = 0;
        monoVoice = nullptr;
        lastMono = mono;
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
        {
            if (mono) monoNoteOn (m.getNoteNumber(), m.getFloatVelocity(), pa, pb, s);
            else      noteOn (m.getNoteNumber(), m.getFloatVelocity(), pa, pb, s);
        }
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
                if (sustained[(size_t) nn])
                {
                    sustained[(size_t) nn] = false;
                    if (mono) { if (monoVoice != nullptr && monoVoice->isActive() && monoVoice->getNote() == nn && numHeld == 0) monoVoice->release(); }
                    else noteOff (nn);
                }
        }
        else if (m.isAllNotesOff())
        {
            for (auto& v : voices) v.release();
            numHeld = 0;
        }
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
// Binary layout: magic, version, parameter XML, then for slots A and B: present flag, name,
// original path, compressed analysis. Projects therefore reopen without the original samples.
static constexpr int stateMagic = 0x32435053;   // "SPC2"

void RecastProcessor::getStateInformation (MemoryBlock& dest)
{
    auto xml = state.copyState().createXml();
    if (uiWidth.load() > 0) xml->setAttribute ("uiWidth", uiWidth.load());
    xml->setAttribute ("preset", getPresetName());
    MemoryOutputStream out (dest, false);
    out.writeInt (stateMagic);
    out.writeInt (1);
    out.writeString (xml->toString (XmlElement::TextFormat().singleLine()));
    for (int slot = 0; slot < 2; ++slot)
    {
        auto pt = patches[(size_t) slot].get();
        out.writeBool (pt != nullptr && pt->stored != nullptr);
        if (pt != nullptr && pt->stored != nullptr)
        {
            out.writeString (pt->name);
            out.writeString (pt->path);
            out.writeInt ((int) pt->stored->getSize());
            out.write (pt->stored->getData(), pt->stored->getSize());
        }
    }
}

void RecastProcessor::setStateInformation (const void* data, int size)
{
    std::unique_ptr<XmlElement> xml;
    struct SlotData { bool present = false; String name, path; MemoryBlock blob; };
    SlotData slots[2];

    MemoryInputStream in (data, (size_t) size, false);
    if (size >= 8 && in.readInt() == stateMagic)
    {
        in.readInt();   // version
        xml = parseXML (in.readString());
        for (auto& sd : slots)
        {
            if (in.isExhausted() || ! in.readBool()) continue;
            sd.present = true;
            sd.name = in.readString();
            sd.path = in.readString();
            const int n = in.readInt();
            if (n > 0 && n <= size) in.readIntoMemoryBlock (sd.blob, n);
        }
    }
    else
    {
        // Milestone 1-6 format: parameter XML with the sample paths only.
        xml = getXmlFromBinary (data, size);
        if (xml != nullptr)
            for (int s = 0; s < 2; ++s)
            {
                slots[s].path = xml->getStringAttribute (s == 0 ? "sampleA" : "sampleB");
                slots[s].present = slots[s].path.isNotEmpty();
            }
    }
    // Projects and presets saved before the rename (v1.0 and earlier) use the tag "SPECTRA".
    if (xml != nullptr && xml->hasTagName ("SPECTRA"))
        xml->setTagName (state.state.getType().toString());
    if (xml == nullptr || ! xml->hasTagName (state.state.getType()))
        return;

    if (xml->hasAttribute ("uiWidth")) uiWidth.store (xml->getIntAttribute ("uiWidth"));
    {
        std::lock_guard<std::mutex> lock (errorMutex);
        presetName = xml->getStringAttribute ("preset", "Init");
    }
    for (auto* attr : { "uiWidth", "preset", "sampleA", "sampleB" }) xml->removeAttribute (attr);
    state.replaceState (ValueTree::fromXml (*xml));

    for (int s = 0; s < 2; ++s)
    {
        auto& sd = slots[s];
        if (! sd.present) { clearSlot (s); continue; }
        std::unique_ptr<Model> model;
        if (sd.blob.getSize() > 0)
            model = deserialiseModel (sd.blob.getData(), sd.blob.getSize());
        if (model != nullptr)
        {
            if (sd.name.isEmpty()) sd.name = File (sd.path).getFileNameWithoutExtension();
            publishPatch (s, sd.name, sd.path, std::move (model), std::make_shared<MemoryBlock> (std::move (sd.blob)));
        }
        else if (sd.path.isNotEmpty() && File (sd.path).existsAsFile())
            loadSample (s, File (sd.path));   // stored analysis missing: analyse the original again
        else
            clearSlot (s);
    }
}

// ------------------------------------------------------------------ presets
File RecastProcessor::getPresetFolder()
{
    auto dir = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Claes Lanng Plugins")
                   .getChildFile ("RECAST").getChildFile ("Presets");
    dir.createDirectory();
    return dir;
}

String RecastProcessor::getPresetName() const
{
    std::lock_guard<std::mutex> lock (errorMutex);
    return presetName;
}

bool RecastProcessor::savePreset (const File& file)
{
    {
        std::lock_guard<std::mutex> lock (errorMutex);
        presetName = file.getFileNameWithoutExtension();
    }
    MemoryBlock mb;
    getStateInformation (mb);
    return file.replaceWithData (mb.getData(), mb.getSize());
}

bool RecastProcessor::loadPreset (const File& file)
{
    MemoryBlock mb;
    if (! file.loadFileAsData (mb) || mb.getSize() < 8) return false;
    const int keepWidth = uiWidth.load();
    setStateInformation (mb.getData(), (int) mb.getSize());
    uiWidth.store (keepWidth);
    std::lock_guard<std::mutex> lock (errorMutex);
    presetName = file.getFileNameWithoutExtension();
    presetIndex = getFactoryPresetNames().size() + getUserPresets().indexOf (file);
    return true;
}

void RecastProcessor::setParam (const char* id, float value)
{
    if (auto* prm = state.getParameter (id))
        prm->setValueNotifyingHost (prm->convertTo0to1 (value));
}

// Factory presets in definition order (the order of the cases in applyFactoryPreset).
static StringArray factoryDefinitions()
{
    return { "Init", "Faithful", "Frozen Drone", "Slow Motion x4", "Glass", "Dark Body", "Breath",
             "Morph Pad", "Pluck", "Lo-Fi Partials",
             "Bell Tower", "Shimmer", "Underwater", "Glitch Loop", "Time Smear", "Hollow", "Whisper",
             "Glide Lead", "Soft Keys", "Stretched Strings", "Sub Body", "Detuned Ghost", "Freeze Scan", "Morph Swell" };
}

StringArray RecastProcessor::getFactoryPresetNames()
{
    // Shown and stepped through as: Init first, then alphabetical.
    StringArray names = factoryDefinitions();
    names.removeString ("Init");
    names.sortNatural();
    names.insert (0, "Init");
    return names;
}

void RecastProcessor::applyFactoryPreset (int displayIndex)
{
    const String name = getFactoryPresetNames()[displayIndex];
    const int index = factoryDefinitions().indexOf (name);
    // Every factory preset starts from the defaults, then changes a few controls.
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (prm))
            rp->setValueNotifyingHost (rp->getDefaultValue());
    using namespace param;
    switch (index)
    {
        case 1:  setParam (attack, 0.0f); setParam (release, 300.0f); setParam (velSens, 0.3f); break;
        case 2:  setParam (freeze, 1.0f); setParam (posStart, 0.4f); setParam (blur, 120.0f); setParam (attack, 400.0f);
                 setParam (release, 1500.0f); setParam (noisePitch, 1.0f); break;
        case 3:  setParam (speed, 0.25f); setParam (attack, 150.0f); setParam (release, 1200.0f); setParam (formantKeep, 1.0f); break;
        case 4:  setParam (formant, 7.0f); setParam (inharm, 0.35f); setParam (balance, -0.6f); setParam (release, 900.0f);
                 setParam (decay, 1500.0f); setParam (sustain, 0.4f); break;
        case 5:  setParam (formant, -5.0f); setParam (formantKeep, 1.0f); setParam (attack, 30.0f); setParam (release, 600.0f); break;
        case 6:  setParam (balance, 0.7f); setParam (noisePitch, 1.0f); setParam (attack, 250.0f); setParam (release, 900.0f);
                 setParam (blur, 60.0f); break;
        case 7:  setParam (loop, 1.0f); setParam (loopStart, 0.25f); setParam (loopEnd, 0.75f); setParam (loopFade, 0.5f);
                 setParam (morph, 0.5f); setParam (attack, 600.0f); setParam (release, 2000.0f); setParam (speed, 0.5f); break;
        case 8:  setParam (decay, 350.0f); setParam (sustain, 0.0f); setParam (release, 250.0f); setParam (transient, 1.0f);
                 setParam (velSens, 0.9f); break;
        case 9:  setParam (partials, 12.0f); setParam (balance, -1.0f); setParam (blur, 30.0f); setParam (quality, 0.0f); break;
        case 10: setParam (inharm, 0.6f); setParam (decay, 3000.0f); setParam (sustain, 0.0f); setParam (release, 3000.0f);
                 setParam (formant, 3.0f); setParam (balance, -0.3f); setParam (velSens, 0.8f); break;
        case 11: setParam (formant, 12.0f); setParam (formantKeep, 1.0f); setParam (blur, 80.0f); setParam (attack, 300.0f);
                 setParam (release, 2500.0f); setParam (partials, 160.0f); break;
        case 12: setParam (formant, -12.0f); setParam (blur, 300.0f); setParam (partials, 24.0f); setParam (attack, 200.0f);
                 setParam (release, 1500.0f); setParam (balance, -0.5f); break;
        case 13: setParam (loop, 1.0f); setParam (loopStart, 0.45f); setParam (loopEnd, 0.5f); setParam (loopFade, 0.0f);
                 setParam (speed, 1.5f); setParam (release, 120.0f); break;
        case 14: setParam (speed, 0.25f); setParam (blur, 400.0f); setParam (attack, 500.0f); setParam (release, 3000.0f); break;
        case 15: setParam (partials, 6.0f); setParam (balance, -1.0f); setParam (inharm, 0.1f); setParam (release, 800.0f); break;
        case 16: setParam (balance, 1.0f); setParam (noisePitch, 1.0f); setParam (formant, 3.0f); setParam (attack, 120.0f);
                 setParam (release, 900.0f); break;
        case 17: setParam (voiceMode, 1.0f); setParam (glide, 120.0f); setParam (attack, 5.0f); setParam (release, 200.0f); setParam (velSens, 0.4f);
                 setParam (partials, 96.0f); setParam (bendRange, 12.0f); break;
        case 18: setParam (decay, 900.0f); setParam (sustain, 0.3f); setParam (release, 500.0f); setParam (velSens, 0.9f);
                 setParam (transient, 0.6f); break;
        case 19: setParam (speed, 0.5f); setParam (attack, 350.0f); setParam (release, 1200.0f); setParam (formantKeep, 1.0f);
                 setParam (loop, 1.0f); setParam (loopStart, 0.3f); setParam (loopEnd, 0.9f); setParam (loopFade, 0.5f); break;
        case 20: setParam (formant, -9.0f); setParam (formantKeep, 1.0f); setParam (partials, 64.0f); setParam (balance, -0.4f); break;
        case 21: setParam (inharm, -0.35f); setParam (blur, 150.0f); setParam (balance, 0.3f); setParam (attack, 400.0f);
                 setParam (release, 2500.0f); break;
        case 22: setParam (freeze, 1.0f); setParam (posStart, 0.15f); setParam (attack, 600.0f); setParam (release, 3000.0f);
                 setParam (blur, 200.0f); break;
        case 23: setParam (morph, 0.75f); setParam (attack, 1500.0f); setParam (release, 3000.0f); setParam (loop, 1.0f);
                 setParam (loopStart, 0.25f); setParam (loopEnd, 0.8f); setParam (loopFade, 0.5f); break;
        default: break;
    }
    std::lock_guard<std::mutex> lock (errorMutex);
    presetName = name;
    presetIndex = displayIndex;
}

Array<File> RecastProcessor::getUserPresets()
{
    auto files = getPresetFolder().findChildFiles (File::findFiles, false, "*.recast;*.spectra");   // .spectra = presets saved before the rename
    // Alphabetical, ignoring upper / lower case.
    std::sort (files.begin(), files.end(), [] (const File& x, const File& y)
               { return x.getFileNameWithoutExtension().compareNatural (y.getFileNameWithoutExtension()) < 0; });
    return files;
}

void RecastProcessor::stepPreset (int delta)
{
    const auto factory = getFactoryPresetNames();
    const auto user = getUserPresets();
    const int total = factory.size() + user.size();
    int idx = presetIndex;
    if (idx < 0 || idx >= total)
    {
        // Find the current preset by name (user presets first: they are what was loaded last).
        const String name = getPresetName();
        idx = -1;
        for (int i = 0; i < user.size() && idx < 0; ++i) if (user[i].getFileNameWithoutExtension() == name) idx = factory.size() + i;
        if (idx < 0) idx = factory.indexOf (name);
        if (idx < 0) idx = delta > 0 ? -1 : 0;
    }
    idx = ((idx + delta) % total + total) % total;
    if (idx < factory.size()) applyFactoryPreset (idx);
    else loadPreset (user[idx - factory.size()]);
}

AudioProcessorEditor* RecastProcessor::createEditor() { return new RecastEditor (*this); }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new recast::RecastProcessor(); }
