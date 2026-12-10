#pragma once

#include "../dsp/Analyzer.h"
#include "../Parameters.h"

namespace uhud::Assist
{
    // A resonance = a narrow peak that sticks out of the locally smoothed spectrum.
    struct Resonance { float freq; float excessDb; float levelDb; };

    // spectrumDb: Analyzer display points, without tilt.
    std::vector<Resonance> findResonances (const std::vector<float>& spectrumDb, int maxCount, float minExcessDb = 5.0f);

    // A dynamic narrow cut that only acts while the resonance rings.
    BandParams fixForResonance (const Resonance& r);

    // Target profiles for EQ Match (relative curves, dB at display points).
    const juce::StringArray& profileNames();
    std::vector<float> profileCurve (int index);

    // Static "make room" cuts where another instance's signal is strong and ours competes with it.
    std::vector<BandParams> unmask (const std::vector<float>& mineDb, const std::vector<float>& otherDb, int maxBands);
}
