#pragma once
#include "Model.h"
#include <juce_core/juce_core.h>
#include <memory>

namespace spectra
{
/** Compact, gzip-compressed binary form of an analysis model, stored in the plugin state so
    projects reopen without the original sample. Amplitudes are 16-bit dB, frequencies are a
    16-bit log2 ratio (about 0.4 cent steps), phases are 8-bit residuals against the phase the
    frequency predicts, noise bands 8-bit dB; everything is delta-coded per partial. */
juce::MemoryBlock serialiseModel (const Model&);

/** Returns nullptr if the data is not a valid model. */
std::unique_ptr<Model> deserialiseModel (const void* data, size_t size);

/** Recomputes the data derived from the partials (active-slot ranges, formant envelopes).
    Called at the end of analysis and after loading. */
void computeDerived (Model&);
}
