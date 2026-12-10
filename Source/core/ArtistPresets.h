#pragma once

#include "../Parameters.h"

class UhudshaizerAudioProcessor;

namespace uhud::Artists
{
    // Vocal EQ starting points "in the style of" underground rap artists. Their engineers do not publish
    // settings, so these are built from how mixing guides describe each sound (rage, jerk, plugg,
    // laid-back) and from common vocal EQ practice. Meant to be tweaked by ear for each voice.
    struct Preset
    {
        juce::String name, tag, description;
        std::vector<BandParams> bands;
        int character = 0;              // index into characterNames()
        bool rage = false;              // distortion from the Rage engine
        float rageAmount = 0.0f, rageMix = 100.0f, rageOut = 0.0f;
        float outGain = 0.0f;
        juce::Colour colour;
    };

    const std::vector<Preset>& all();

    // Replaces the bands and sets character / Rage / output as one undoable step.
    void apply (UhudshaizerAudioProcessor&, const Preset&);
}
