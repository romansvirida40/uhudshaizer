#pragma once

#include "../dsp/Analyzer.h"
#include "../dsp/FilterMath.h"

namespace uhud::Detect
{
    // DETECT: listens to the input for a few seconds, compares the long-term spectrum (with the current
    // EQ applied) against a target tonal balance for the chosen kind of sound, and proposes bands that
    // remove what sticks out and add what is missing.
    // Dynamic: a problem that comes and goes (sibilance, harsh flashes) -> a dynamic cut, not a static one.
    enum class Kind { Excess, Deficit, Rumble, Resonance, Dynamic };

    struct Suggestion
    {
        Kind kind = Kind::Excess;
        float freq = 1000.0f;           // centre of the problem
        float loHz = 800.0f, hiHz = 1250.0f;  // extent of the problem (for the graph)
        float deviationDb = 0.0f;       // + too much, - too little (relative to the target)
        BandParams band;                // the band that fixes it
        juce::String name, hint;

        bool isCut() const noexcept { return kind != Kind::Deficit; }
    };

    // Kinds of sound, each with its own target balance and frequency range.
    const juce::StringArray& sourceNames();

    struct Options
    {
        int source = 0;                 // index into sourceNames()
        float amount = 0.7f;            // 0..1, scales the proposed gains
        float thresholdDb = 3.0f;       // broad deviations below this are ignored
        double sampleRate = 44100.0;
        int maxSuggestions = 6;
        const Analyzer::Temporal* temporal = nullptr;   // band level statistics over time (optional)
    };

    // Tolerance corridor (dB) of a target at a frequency: commercial references vary more at the
    // extremes than in the mids, so deviations there must be bigger before they count.
    float toleranceDb (float hz);
    // Equivalent Rectangular Bandwidth rate (Glasberg & Moore 1990), the frequency scale of hearing.
    float erbRate (float hz);

    // Target balance at the analyzer display points (dB, power density, relative).
    std::vector<float> targetCurve (int source);

    // inputDb: Analyzer::getDetectAverage (Pre). current: the EQ as it is now (its static curve is
    // applied to the input before comparing, so applied fixes disappear from the list).
    std::vector<Suggestion> analyse (const std::vector<float>& inputDb,
                                     const std::array<BandParams, kNumBands>& current,
                                     const Options& options);

    // The smoothed deviation from the target after normalisation (for tests and display).
    std::vector<float> deviation (const std::vector<float>& inputDb,
                                  const std::array<BandParams, kNumBands>& current,
                                  const Options& options);
}
