#include "Parameters.h"

namespace recast::param
{
using namespace juce;
using APF = AudioParameterFloat;
using APB = AudioParameterBool;
using APC = AudioParameterChoice;
using API = AudioParameterInt;

static NormalisableRange<float> skewed (float lo, float hi, float centre)
{
    NormalisableRange<float> r (lo, hi);
    r.setSkewForCentre (centre);
    return r;
}

static AudioParameterFloatAttributes withLabel (const String& unit, int decimals = 2)
{
    return AudioParameterFloatAttributes()
        .withLabel (unit)
        .withStringFromValueFunction ([decimals, unit] (float v, int)
        {
            String t = decimals == 0 ? String (roundToInt (v)) : String (v, decimals);
            if (unit == "ms" && v >= 1000.0f) t = String (v / 1000.0f, 2) + " s";
            else if (unit.isNotEmpty()) t << " " << unit;
            return t;
        });
}

static String noteName (int midi)
{
    // FL Studio convention: middle C (MIDI 60) = C5.
    return MidiMessage::getMidiNoteName (midi, true, true, 5);
}

AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    auto pid = [] (const char* id) { return ParameterID { id, 1 }; };

    // ---- Playback
    l.add (std::make_unique<APF> (pid (posStart), "Position", NormalisableRange<float> (0.0f, 1.0f), 0.0f,
                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100)) + " %"; })));
    l.add (std::make_unique<APF> (pid (speed), "Speed", skewed (0.25f, 4.0f, 1.0f), 1.0f,
                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return "x" + String (v, 2); })));
    l.add (std::make_unique<APB> (pid (freeze), "Freeze", false));
    l.add (std::make_unique<APB> (pid (loop), "Loop", false));
    l.add (std::make_unique<APF> (pid (loopStart), "Loop Start", NormalisableRange<float> (0.0f, 1.0f), 0.3f,
                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100)) + " %"; })));
    l.add (std::make_unique<APF> (pid (loopEnd), "Loop End", NormalisableRange<float> (0.0f, 1.0f), 0.8f,
                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100)) + " %"; })));
    l.add (std::make_unique<APF> (pid (loopFade), "Loop Crossfade", NormalisableRange<float> (0.0f, 1.0f), 0.3f,
                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100)) + " %"; })));

    l.add (std::make_unique<APB> (pid (loopSnap), "Loop Snap", true));

    // ---- Tone
    l.add (std::make_unique<APF> (pid (balance), "Harmonic/Noise", NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
                                  {
                                      if (std::abs (v) < 0.005f) return String ("Both");
                                      return v < 0 ? "Harm " + String (roundToInt (-v * 100)) + " %"
                                                   : "Noise " + String (roundToInt (v * 100)) + " %";
                                  })));
    l.add (std::make_unique<API> (pid (partials), "Partials", 1, 512, 512));
    l.add (std::make_unique<APF> (pid (inharm), "Inharmonicity", skewed (-1.0f, 1.0f, 0.0f), 0.0f, withLabel ("", 2)));
    l.add (std::make_unique<APF> (pid (formant), "Formant", NormalisableRange<float> (-12.0f, 12.0f), 0.0f, withLabel ("st", 1)));
    l.add (std::make_unique<APB> (pid (formantKeep), "Formant Preserve", false));
    l.add (std::make_unique<APF> (pid (blur), "Blur", skewed (0.0f, 500.0f, 60.0f), 0.0f, withLabel ("ms", 0)));
    l.add (std::make_unique<APB> (pid (noisePitch), "Noise Follows Pitch", false));

    // ---- Morph
    l.add (std::make_unique<APF> (pid (morph), "Morph A-B", NormalisableRange<float> (0.0f, 1.0f), 0.0f,
                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100)) + " %"; })));

    l.add (std::make_unique<API> (pid (rootB), "B Root Note", 0, 127, 0,
                                  AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return v == 0 ? String ("Auto") : noteName (v); })));
    l.add (std::make_unique<APF> (pid (tuneB), "B Tune", NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f,
                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
                                  {
                                      const int cents = roundToInt (v * 100.0f);
                                      if (cents == 0) return String ("0 st");
                                      const int st = cents / 100, ct = std::abs (cents % 100);
                                      String t = (cents > 0 ? "+" : "-") + String (std::abs (st)) + " st";
                                      if (ct != 0) t << " " << ct << " ct";
                                      return t;
                                  })));

    // ---- Amp
    l.add (std::make_unique<APF> (pid (attack),  "Attack",  skewed (0.0f, 5000.0f, 200.0f), 1.0f, withLabel ("ms", 0)));
    l.add (std::make_unique<APF> (pid (decay),   "Decay",   skewed (1.0f, 10000.0f, 500.0f), 500.0f, withLabel ("ms", 0)));
    l.add (std::make_unique<APF> (pid (sustain), "Sustain", NormalisableRange<float> (0.0f, 1.0f), 1.0f,
                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100)) + " %"; })));
    l.add (std::make_unique<APF> (pid (release), "Release", skewed (1.0f, 10000.0f, 500.0f), 150.0f, withLabel ("ms", 0)));
    l.add (std::make_unique<APF> (pid (velSens), "Velocity", NormalisableRange<float> (0.0f, 1.0f), 0.7f,
                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100)) + " %"; })));
    l.add (std::make_unique<APF> (pid (transient), "Transient", NormalisableRange<float> (0.0f, 1.0f), 1.0f,
                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100)) + " %"; })));

    // ---- Global
    l.add (std::make_unique<API> (pid (root), "Root Note", 0, 127, 0,
                                  AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return v == 0 ? String ("Auto") : noteName (v); })));
    l.add (std::make_unique<APF> (pid (glide), "Glide", skewed (0.0f, 2000.0f, 150.0f), 0.0f, withLabel ("ms", 0)));
    l.add (std::make_unique<APF> (pid (bendRange), "Bend Range", NormalisableRange<float> (0.0f, 24.0f, 1.0f), 2.0f, withLabel ("st", 0)));
    l.add (std::make_unique<APC> (pid (quality), "Quality", StringArray { "Eco", "Normal", "High", "Ultra" }, 2));
    l.add (std::make_unique<APF> (pid (gain), "Output", NormalisableRange<float> (-36.0f, 12.0f), 0.0f, withLabel ("dB", 1)));
    l.add (std::make_unique<APC> (pid (voiceMode), "Voice Mode", StringArray { "Poly", "Mono" }, 0));
    return l;
}

Refs::Refs (AudioProcessorValueTreeState& s)
{
    auto p = [&] (const char* id) { auto* r = s.getRawParameterValue (id); jassert (r != nullptr); return r; };
    posStart = p (param::posStart); speed = p (param::speed); freeze = p (param::freeze); loop = p (param::loop);
    loopStart = p (param::loopStart); loopEnd = p (param::loopEnd); loopFade = p (param::loopFade); loopSnap = p (param::loopSnap);
    balance = p (param::balance); partials = p (param::partials); inharm = p (param::inharm);
    formant = p (param::formant); formantKeep = p (param::formantKeep); blur = p (param::blur);
    noisePitch = p (param::noisePitch); morph = p (param::morph); rootB = p (param::rootB); tuneB = p (param::tuneB);
    attack = p (param::attack); decay = p (param::decay); sustain = p (param::sustain); release = p (param::release);
    velSens = p (param::velSens); transient = p (param::transient);
    root = p (param::root); glide = p (param::glide); bendRange = p (param::bendRange);
    quality = p (param::quality); gain = p (param::gain); voiceMode = p (param::voiceMode);
}
}
