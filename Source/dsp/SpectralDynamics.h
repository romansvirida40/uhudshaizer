#pragma once

#include "FilterMath.h"
#include <array>

namespace uhud
{
    // Spectral Dynamics: an STFT processor (2048-point, 75 % overlap, sqrt-Hann) that applies
    // dynamic gain per FFT bin. Every band with Dynamic + Spectral enabled contributes a weight
    // curve (its own filter shape); each bin is compared with the band threshold independently,
    // so only the frequencies that actually exceed the threshold inside the band are processed —
    // the rest of the band stays untouched.
    // Latency = kFftSize samples while active.
    class SpectralDynamics
    {
    public:
        static constexpr int kOrder = 11;
        static constexpr int kFftSize = 1 << kOrder;
        static constexpr int kHop = kFftSize / 4;
        static constexpr int kBins = kFftSize / 2 + 1;

        void prepare (double sampleRate);
        void reset() noexcept;

        // Audio thread, block start. Returns true if any spectral band is active.
        bool setBandParams (const std::array<BandParams, kNumBands>& params) noexcept;

        void process (float* const* channels, int numChannels, int numSamples,
                      const float* const* sidechain = nullptr, int sidechainChannels = 0) noexcept;

        static int getLatencySamples() noexcept { return kFftSize; }

        // average gain change (dB) applied by a band in the last frame (GUI)
        float getBandActivityDb (int band) const noexcept { return activity[(size_t) band].load (std::memory_order_relaxed); }

    private:
        void processFrame (int ch, bool haveSc) noexcept;
        void rebuildWeights() noexcept;

        juce::dsp::FFT fft { kOrder };
        double sampleRate = 44100.0;

        std::array<BandParams, kNumBands> bands {};
        std::array<int, kNumBands> activeList {};
        int numActive = 0;
        bool weightsDirty = true;

        std::vector<float> window;                 // sqrt-Hann
        std::vector<float> weights;                // [band * kBins + bin]
        std::vector<float> atkCoef, relCoef;       // per active band (frame rate)

        std::vector<float> inFifo[2], outAccum[2], scFifo[2];
        std::vector<float> scFrame, scLevelDb;     // sidechain spectrum of the current frame
        std::vector<float> envDb[2];               // [band * kBins + bin] envelopes in dB
        std::vector<float> frame;
        int writePos = 0;
        int hopCounter = 0;
        int64_t sampleCounter = 0;

        std::array<std::atomic<float>, kNumBands> activity {};
    };
}
