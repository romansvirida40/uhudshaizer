#pragma once

#include "../dsp/FilterMath.h"

namespace uhud
{
    // Converts an arbitrary target EQ curve (dB at log-spaced frequencies) into a small set of
    // real EQ bands. Used by EQ Sketch (curve drawn with the mouse) and EQ Match.
    //
    // Greedy residual fitting: repeatedly find the largest deviation of the residual, place a
    // bell (or a shelf at the spectrum edges) with the measured width, refine its gain by least
    // squares, subtract its true response, repeat.
    namespace CurveFitter
    {
        struct Options
        {
            int maxBands = 8;
            float toleranceDb = 0.6f;
            float minHz = 20.0f, maxHz = 20000.0f;
            bool allowShelves = true;
        };

        std::vector<BandParams> fit (const std::vector<float>& freqs, const std::vector<float>& targetDb, const Options& o);

        // 1/N-octave smoothing on log-spaced data.
        std::vector<float> smoothOctave (const std::vector<float>& freqs, const std::vector<float>& db, float fractionOfOctave);
    }
}
