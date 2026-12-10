#pragma once

#include "../Parameters.h"
#include <array>

namespace uhud
{
    // Non-linear post-EQ stage, always running inside the oversampler:
    //   character saturation (Clean / Subtle / Warm)  ->  Rage distortion (3 levels)
    //
    // Rage distortion = drive -> biased tanh soft clipping blended with a sine wave-folder ->
    // hard clipping at a level-dependent ceiling -> DC blocker -> make-up / output gain ->
    // safety limiter -> dry / wet mix. Every level parameter is smoothed, so switching
    // levels morphs the curve instead of jumping, and engaging Rage is a 50 ms cross-fade.
    class RageEngine
    {
    public:
        struct LevelShape
        {
            float drive, bias, fold, ceiling, mix, makeupDb;
        };

        static LevelShape shapeForLevel (int level) noexcept;
        // Continuous 0..100 % : interpolates between the three level shapes
        // (0 % = barely touched, 35 % = СЛАБО, 70 % = СРЕДНЕ, 100 % = СО ВСЕЙ СИЛЫ).
        static LevelShape shapeForAmount (float amountPercent) noexcept;

        void prepare (double sampleRate, int maxBlockSize, int numChannels);
        void reset() noexcept;

        // index 0..3 => 1x, 2x, 4x, 8x. Only call when output is silent / at a transition point.
        void setOversamplingIndex (int index) noexcept;
        int getOversamplingIndex() const noexcept { return osIndex; }
        int getLatencySamples() const noexcept;
        int getLatencyForIndex (int index) const noexcept;

        struct Settings
        {
            bool rageOn = false;
            float amount = 20.0f;          // 0..100 %
            float mixPercent = 100.0f;
            float outputDb = 0.0f;
            Character character = Character::Clean;
        };

        void process (juce::dsp::AudioBlock<float>& block, const Settings& s) noexcept;

        // Static transfer curve (for tests / visualisation), no smoothing, no DC blocker.
        static float shapeSample (float x, const LevelShape& p) noexcept;

    private:
        void processOversampled (juce::dsp::AudioBlock<float>& block) noexcept;

        std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 4> oversamplers;
        int osIndex = 2;
        double baseRate = 44100.0;
        int numCh = 2;

        using Smooth = juce::SmoothedValue<float>;
        Smooth rageAmount, drive, bias, fold, ceiling, levelMix, makeup, userMix, userOut;
        std::array<Smooth, kNumCharacters> characterAmount;   // index 0 (Clean) unused
        float impact = 0.0f, impactDecay = 0.999f;           // activation "hit"
        bool wasOn = false;
        float dcX[2] {}, dcY[2] {};
        float dcR = 0.999f;
        double smoothingRate = 0.0;

        void resetSmoothers (double rate);
    };
}
