#pragma once

#include "FilterMath.h"
#include <array>

namespace uhud
{
    // Minimum-phase (IIR) EQ engine: 24 bands of cascaded TPT state-variable filters.
    //  - parameter smoothing (log-frequency, gain, Q) updated every 16 samples
    //  - per-band Stereo / Left / Right / Mid / Side processing
    //  - dynamic EQ (band-pass detector, attack / release envelope, range, threshold)
    //  - structural changes (type / slope / stereo mode / on-off) are cross-faded -> no clicks
    //  - band solo (listen to the band region)
    // Used for Zero Latency mode (at the host rate) and Natural Phase mode (2x oversampled).
    class IIREQEngine
    {
    public:
        void prepare (double sampleRate, int maxBlockSize, int numChannels);
        void reset();

        // Call at the start of every block (audio thread, no allocation).
        void setBandParams (const std::array<BandParams, kNumBands>& params) noexcept;

        // In-place processing of up to 2 channels.
        // sidechain: optional external detector input (bands with extSidechain use it)
        void process (float* const* channels, int numChannels, int numSamples,
                      const float* const* sidechain = nullptr, int sidechainChannels = 0) noexcept;

        // Current dynamic gain offset of a band in dB (for the GUI).
        float getDynamicGainDb (int band) const noexcept { return bands[(size_t) band].dynGainDb.load (std::memory_order_relaxed); }

        double getSampleRate() const noexcept { return sampleRate; }

    private:
        static constexpr int kSubBlock = 16;

        struct BandState
        {
            BandParams target, current;
            juce::SmoothedValue<double> logFreq, gain, logQ;
            juce::SmoothedValue<double> dynRange, threshold;
            double amount = 0.0;            // 0 = band out of circuit, 1 = fully in
            bool pendingStructural = false;
            bool initialised = false;

            BandDesign design;
            double s1[2][kMaxStages] {}, s2[2][kMaxStages] {};

            FilterStage detector;
            double d1[2] {}, d2[2] {};
            double envelope = 0.0;          // linear peak envelope
            double dynMixPrev = 1.0;        // engagement of dynamic cut / notch / transient bands
            double fastEnv = 0.0, slowEnv = 0.0;
            double attackCoef = 0.0, releaseCoef = 0.0;
            std::atomic<float> dynGainDb { 0.0f };

            void clearState() noexcept;
        };

        void applyStructural (BandState& b) noexcept;
        void processBandChunk (BandState& b, float* const* ch, int numChannels, int start, int n,
                               double amountStart, double amountEnd,  // by value, scaled by dynamics
                               const float* const* sc, int scChannels) noexcept;

        std::array<BandState, kNumBands> bands;
        double sampleRate = 44100.0;

        // solo
        FilterStage soloFilter;
        double soloS1[2] {}, soloS2[2] {};
        double soloAmount = 0.0;
        int soloBand = -1;
        std::vector<float> soloInput[2];
    };
}
