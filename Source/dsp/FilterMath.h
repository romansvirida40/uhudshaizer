#pragma once

#include "../Parameters.h"
#include <complex>
#include <array>

namespace uhud
{
    // Shared filter mathematics.
    //
    // Every band is realised as a cascade of topology-preserving-transform (TPT) state-variable
    // filters (Andy Simper / Cytomic design) plus an optional one-pole stage. The SVF is stable under
    // per-sample modulation, which is what makes dynamic EQ and smooth automation click-free.
    //
    // The magnitude functions below evaluate exactly the same transfer functions that the DSP runs,
    // so the curve drawn on screen is the real response of the processor.

    struct FilterStage
    {
        // FracShelf: (s + r) / (s + 1) one-pole shelf, used in cascades to build fractional slopes
        enum class Kind { SVF, OnePoleLP, OnePoleHP, FracShelf };
        Kind kind = Kind::SVF;
        double g = 0.1, k = 1.0;            // prewarped cutoff & damping
        double m0 = 1.0, m1 = 0.0, m2 = 0.0; // output mix: m0*x + m1*bp + m2*lp
        double a1 = 0, a2 = 0, a3 = 0;       // derived SVF coefficients
        double G = 0;                        // derived one-pole coefficient
        double analogFc = 1000.0;            // cutoff of the equivalent analog prototype (Hz)

        void finalise() noexcept
        {
            a1 = 1.0 / (1.0 + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
            G = g / (1.0 + g);
        }

        // Analog prototype response at normalised s (s = j*w/wc).
        std::complex<double> responseAt (std::complex<double> s) const noexcept;
    };

    constexpr int kFracSections = 5;
    constexpr int kMaxStages = 9 + kFracSections; // 8 SVF + 1 one-pole (order 16) + fractional-slope shelves

    struct BandDesign
    {
        FilterStage stages[kMaxStages];
        int numStages = 0;
        double outputScale = 1.0;            // used by Tilt Shelf

        void addStage (const FilterStage& s) noexcept
        {
            if (numStages < kMaxStages) stages[numStages++] = s;
        }
    };

    // Evaluates the response of a whole band set (designs computed once, evaluated many times).
    struct CurveCalculator
    {
        void build (const std::array<BandParams, kNumBands>& params, double sampleRate, bool analog,
                    const float* dynamicGainDb = nullptr);
        double bandDb (int band, double f) const;
        double totalDb (double f) const;
        bool isActive (int band) const noexcept { return active[(size_t) band]; }

        std::array<BandDesign, kNumBands> designs;
        std::array<bool, kNumBands> active {};
        double fs = 44100.0;
        bool analogResponse = false;
    };

    namespace FilterMath
    {
        // Designs a band at a given sample rate. gainDb overrides p.gain (dynamic EQ).
        BandDesign design (const BandParams& p, float gainDb, double sampleRate);

        // Magnitude (linear) of a design at frequency f.
        //  analog = true -> ideal analog-prototype response (used for Linear Phase mode, no cramping)
        double magnitude (const BandDesign& d, double f, double sampleRate, bool analog);

        // Real-valued zero-phase response (signed magnitude is not needed; returns |H|).
        double bandMagnitudeDb (const BandParams& p, float gainDb, double f, double sampleRate, bool analog);

        // Bell shape helper used by fitters (analog).
        double bellDb (double freq, double gainDb, double q, double f);

        inline double bandwidthToQ (double octaves)
        {
            const auto p = std::pow (2.0, octaves);
            return std::sqrt (p) / (p - 1.0);
        }
    }
}
