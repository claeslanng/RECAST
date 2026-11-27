#pragma once
#include <juce_core/juce_core.h>
#include "../Parameters.h"

namespace recast::ui
{
/** Hover help for every parameter: what it does, then a practical tip. */
inline juce::String tooltipFor (const juce::String& id)
{
    using namespace param;
    static const std::map<juce::String, const char*> tips {
        { morph,       "Morph A to B: blends sample A into sample B harmonic by harmonic (the 3rd harmonic of A glides into the 3rd of B).\nTip: load a sound on B first, then automate Morph for evolving pads." },
        { rootB,       "B Root: the note sample B was recorded at. Auto uses the detected pitch.\nTip: if B sounds an octave off or out of key against A, set its real note here." },
        { tuneB,       "B Tune: moves sample B up or down (semitones and cents) before morphing.\nTip: +12 / -12 for octave layers, or a few cents for a detuned, wider blend." },
        { speed,       "Stretch: how fast the sound plays through the sample, without changing pitch (x0.25 = four times slower).\nTip: slow it down on short sounds to turn them into pads." },
        { formant,     "Formant: shifts the spectral envelope (the body / vowel of the sound) up or down, keeping the pitch.\nTip: negative values sound bigger and darker, positive smaller and brighter." },
        { inharm,      "Inharmonicity: stretches (+) or squeezes (-) the upper partials away from perfect harmonics.\nTip: small positive values sound like piano strings, large ones like bells and metal." },
        { partials,    "Partials: how many sine partials play, strongest first.\nTip: turn it right down (4-20) for a clean, hollow, organ-like version of the sound." },
        { blur,        "Blur: smooths the partial levels over time, softening fast changes.\nTip: combine with Freeze or slow Stretch for smooth, dreamy textures." },
        { posStart,    "Position: where in the sample each note starts (also the Freeze point).\nTip: click or drag on the partial map to set it visually." },
        { loopStart,   "Loop Start: where the loop begins (share of the sample length).\nTip: right-click the partial map to set loop points by ear." },
        { loopEnd,     "Loop End: where the loop jumps back to Loop Start.\nTip: pick a steady part of the sound for the smoothest loops." },
        { loopFade,    "Loop X-Fade: crossfade length before the loop end, as a share of the loop. Partials glide into their partners, so there are no clicks.\nTip: 30-50 % works for most sounds; 0 % gives rhythmic, glitchy loops." },
        { balance,     "Balance (harmonic / noise): left plays only the sine partials, centre both layers, right only the noise layer.\nTip: go left for clean tones, right for breath and air." },
        { transient,   "Transient: level of the original attack (the first 30 ms of the sample).\nTip: lower it for softer, bowed-sounding notes; keep it up for plucks and hits." },
        { attack,      "Attack: time to fade in after a key is pressed." },
        { decay,       "Decay: time to fall from full level to the Sustain level." },
        { sustain,     "Sustain: level held while the key is down.\nTip: set it to 0 % with a short Decay for plucks." },
        { release,     "Release: fade-out time after the key is released." },
        { velSens,     "Velocity: how much key velocity changes the level. 0 % = every note equally loud." },
        { root,        "Root: the note sample A was recorded at. Auto uses the detected pitch (shown on the A button).\nTip: set it if a sound plays in the wrong key or octave." },
        { glide,       "Glide: time to slide in pitch from the previous note to the next.\nTip: 80-200 ms with legato playing for lead lines." },
        { bendRange,   "Bend: pitch-wheel range in semitones (default 2)." },
        { quality,     "Quality: maximum partials per voice (Eco 64, Normal 128, High 256, Ultra 512).\nTip: lower it if your CPU struggles with big chords; the footer shows the current CPU use." },
        { gain,        "Output: final volume. Lower it if big chords clip." },
    };
    auto it = tips.find (id);
    return it != tips.end() ? juce::String (it->second) : juce::String();
}
}
