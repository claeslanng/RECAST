#pragma once
#include "Model.h"
#include <vector>

namespace recast
{
/** Finds loop points where the sound matches itself, so sustained loops don't bump or tick.

    RECAST loops in the partial domain (oscillators keep their phase across the wrap), so the
    equivalent of "zero-crossing snapping" is matching the *spectrum* at the loop start and end:
    the level of every frequency band, the partial frequencies (vibrato position) and the noise. */
class LoopFinder
{
public:
    explicit LoopFinder (const Model&);

    struct Loop { double start = 0, end = 0; float cost = 0; };   // fractions of the length

    /** Best loop in the sustained part of the sound. */
    Loop findBest() const;

    /** Moves user-chosen loop points (fractions) to nearby matching frames: the start to the most
        stable frame within ~60 ms, the end to the frame within +-15 % of the loop length that best
        matches the start. */
    Loop snap (double start, double end) const;

    /** How different the sound is at two points (fractions); about 0-2 is seamless, 5+ audible. */
    float matchCost (double start, double end) const { return F < 8 ? 0.0f : distance (frameOf (start), frameOf (end)); }

    /** Sustained region (fractions), for display. */
    double sustainStart() const { return frac (s0); }
    double sustainEnd() const   { return frac (s1); }

private:
    static constexpr int bands = 40;
    float distance (int a, int b) const;
    double frac (int f) const;
    int frameOf (double fraction) const;

    const Model& m;
    int F = 0, s0 = 0, s1 = 0;
    std::vector<float> feat;      // [f * bands + b] dB
    std::vector<float> level;     // [f] total dB
    std::vector<float> pitchDev;  // [f] cents offset of the strongest partials (vibrato position)
    std::vector<float> stability; // [f] distance to neighbouring frames
};
}
