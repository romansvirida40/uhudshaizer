#pragma once

#include "FilterMath.h"
#include <array>
#include <complex>

namespace uhud
{
    // Linear-phase EQ.
    //
    // The complete EQ (all bands, including per-band L / R / M / S routing) is converted into a 2x2
    // matrix of symmetric FIR filters:
    //      Lout = A*L + B*R,   Rout = C*L + D*R
    //   A = 0.5 (HM + HS) HL,  B = 0.5 (HM - HS) HR,  C = 0.5 (HM - HS) HL,  D = 0.5 (HM + HS) HR
    // (HL/HR/HM/HS = product of the zero-phase magnitudes of the Stereo+Left / Stereo+Right / Mid /
    // Side bands). The FIRs are designed on a background thread and run with a uniformly partitioned
    // overlap-save FFT convolution. New filters are cross-faded in, so edits never click.
    // Latency = length / 2 + kBlock samples.
    class LinearPhaseEQ : private juce::Thread
    {
    public:
        static constexpr int kBlock = 256;
        static constexpr int kMaxLength = 16384;

        LinearPhaseEQ();
        ~LinearPhaseEQ() override;

        void prepare (double sampleRate);            // not on the audio thread
        void reset();                                // audio thread safe (clears history)

        // Message thread: request a new design. Cheap; work happens on the background thread.
        void requestDesign (const std::array<BandParams, kNumBands>& params, int lengthTaps);

        // Audio thread.
        void process (float* const* channels, int numChannels, int numSamples) noexcept;
        int getLatencySamples() const noexcept { return latencySamples.load(); }
        bool isReady() const noexcept { return activeSet.load() >= 0; }

        static int lengthForChoice (int choiceIndex) noexcept
        {
            return choiceIndex <= 0 ? 2048 : (choiceIndex == 1 ? 8192 : 16384);
        }

    private:
        using Cpx = std::complex<float>;
        static constexpr int kFftSize = kBlock * 2;
        static constexpr int kBins = kBlock + 1;
        static constexpr int kMaxPartitions = kMaxLength / kBlock;

        struct FilterSet
        {
            int length = 0;
            int numPartitions = 0;
            bool crossTerms = false;
            std::vector<Cpx> spectra[4];             // [filter][partition * kBins + bin]
        };

        void run() override;
        void designInto (FilterSet& set, const std::array<BandParams, kNumBands>& params, int length);
        void processBlock (int ch0, int numChannels) noexcept;  // one kBlock

        juce::dsp::FFT fft { 9 };                   // 512 point (2 * kBlock)

        // shared design request (message thread -> worker)
        juce::SpinLock requestLock;
        std::array<BandParams, kNumBands> requestedParams {};
        int requestedLength = 8192;
        bool hasRequest = false;
        uint64_t lastRequestHash = 0;

        // filter sets: active / fading / ready, owned by the audio thread; worker writes free slots
        FilterSet sets[3];
        std::atomic<int> activeSet { -1 }, fadingSet { -1 }, readySet { -1 };
        int fadePos = 0;
        static constexpr int kFadeBlocks = 16;
        bool hardSwitch = false;  // length changed -> fade out / in instead of cross-fade
        int hardStage = 0;

        std::atomic<int> latencySamples { 8192 / 2 + kBlock };
        double sampleRate = 44100.0;

        // streaming state
        std::vector<float> inBlock[2], prevBlock[2], outBlock[2];
        std::vector<Cpx> fdl[2];                    // frequency-domain delay line [partition * kBins + bin]
        int fdlPos = 0;
        int ioPos = 0;
        std::vector<float> fftBuffer;
        std::vector<Cpx> accum[2], accumOld[2];
        std::vector<float> tmpOut[2];
    };
}
