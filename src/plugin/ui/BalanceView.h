#pragma once
#include "../PluginProcessor.h"

namespace spectra::ui
{
/** Bars per harmonic (or per frequency band for unpitched sounds): teal = sine energy,
    pink = noise energy around that frequency, at the playhead of the newest voice
    (or averaged over the whole sound when nothing plays). */
class BalanceView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit BalanceView (SpectraProcessor&);
    void paint (juce::Graphics&) override;
    void refresh();

private:
    void compute (const Model&, double timeOrNeg);

    SpectraProcessor& proc;
    static constexpr int numBars = 48;
    float harm[numBars] {}, noise[numBars] {};   // powers
    float shownH[numBars] {}, shownN[numBars] {}; // smoothed dB heights 0..1
    uint64_t avgGen = (uint64_t) -1;
    float avgH[numBars] {}, avgN[numBars] {};
};
}
