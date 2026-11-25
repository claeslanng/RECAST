#pragma once
#include <juce_core/juce_core.h>
#include "engine/Model.h"
#include "engine/Pitch.h"
#include <memory>

namespace spectra
{
/** One loaded sound (slot A or B): its analysis model plus where it came from.
    Immutable once published to the audio thread. */
struct Patch
{
    juce::String name;                    // file name without extension
    juce::String path;                    // original location (may no longer exist)
    std::shared_ptr<const Model> model;   // never null for a published patch
    std::shared_ptr<const juce::MemoryBlock> stored;   // compressed model for the project state

    double rootMidi() const { return hzToMidi (model->f0); }
};
}
