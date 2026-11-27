#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace recast::param
{
// Parameter IDs. Never rename these: hosts store automation by ID.
// Playback
inline constexpr auto posStart   = "posStart";
inline constexpr auto speed      = "speed";
inline constexpr auto freeze     = "freeze";
inline constexpr auto loop       = "loop";
inline constexpr auto loopStart  = "loopStart";
inline constexpr auto loopEnd    = "loopEnd";
inline constexpr auto loopFade   = "loopFade";
inline constexpr auto loopSnap   = "loopSnap";
// Tone
inline constexpr auto balance    = "balance";
inline constexpr auto partials   = "partials";
inline constexpr auto inharm     = "inharm";
inline constexpr auto formant    = "formant";
inline constexpr auto formantKeep= "formantKeep";
inline constexpr auto blur       = "blur";
inline constexpr auto noisePitch = "noisePitch";
// Morph
inline constexpr auto morph      = "morph";
inline constexpr auto rootB      = "rootB";
inline constexpr auto tuneB      = "tuneB";
// Amp
inline constexpr auto attack     = "attack";
inline constexpr auto decay      = "decay";
inline constexpr auto sustain    = "sustain";
inline constexpr auto release    = "release";
inline constexpr auto velSens    = "velSens";
inline constexpr auto transient  = "transient";
// Global
inline constexpr auto root       = "root";
inline constexpr auto glide      = "glide";
inline constexpr auto bendRange  = "bendRange";
inline constexpr auto quality    = "quality";
inline constexpr auto gain       = "gain";
inline constexpr auto voiceMode  = "voiceMode";

/** Max partials per voice and channel for each Quality setting. */
inline constexpr int qualityPartials[] = { 64, 128, 256, 512 };

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

/** Cached raw parameter pointers so the audio thread never looks parameters up by string. */
struct Refs
{
    explicit Refs (juce::AudioProcessorValueTreeState&);
    std::atomic<float> *posStart, *speed, *freeze, *loop, *loopStart, *loopEnd, *loopFade, *loopSnap,
                       *balance, *partials, *inharm, *formant, *formantKeep, *blur, *noisePitch,
                       *morph, *rootB, *tuneB, *attack, *decay, *sustain, *release, *velSens, *transient,
                       *root, *glide, *bendRange, *quality, *gain, *voiceMode;
};
}
