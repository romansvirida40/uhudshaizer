#pragma once

#include <JuceHeader.h>

namespace uhud
{
    constexpr int kNumBands = 24;

    enum class FilterType
    {
        Bell = 0, LowShelf, HighShelf, LowPass, HighPass, Notch, BandPass, TiltShelf, AllPass
    };
    constexpr int kNumFilterTypes = 9;

    enum class StereoMode { Stereo = 0, Left, Right, Mid, Side };

    enum class ProcessingMode { ZeroLatency = 0, NaturalPhase, LinearPhase };

    enum class Character { Clean = 0, Subtle, Warm };

    // Slope choices (dB/oct). Index -> filter order.
    const juce::StringArray& slopeNames();
    int slopeIndexToOrder (int index);              // 6 dB/oct = order 1 ...
    constexpr int kMaxOrder = 16;                   // 96 dB/oct

    const juce::StringArray& filterTypeNames();
    const juce::StringArray& stereoModeNames();
    const juce::StringArray& processingModeNames();
    const juce::StringArray& characterNames();
    const juce::StringArray& rageLevelNames();
    const juce::StringArray& oversamplingNames();
    const juce::StringArray& linearPhaseLengthNames();

    // ---- parameter IDs --------------------------------------------------------------------
    namespace ID
    {
        juce::String band (int bandIndex, const char* suffix); // e.g. "b3_freq"

        // per-band suffixes
        inline constexpr const char* used      = "used";
        inline constexpr const char* type      = "type";
        inline constexpr const char* freq      = "freq";
        inline constexpr const char* gain      = "gain";
        inline constexpr const char* q         = "q";
        inline constexpr const char* slope     = "slope";
        inline constexpr const char* stereo    = "stereo";
        inline constexpr const char* dynOn     = "dyn";
        inline constexpr const char* dynRange  = "range";
        inline constexpr const char* threshold = "thresh";
        inline constexpr const char* attack    = "attack";
        inline constexpr const char* release   = "release";
        inline constexpr const char* spectral  = "spectral";
        inline constexpr const char* solo      = "solo";
        inline constexpr const char* bypass    = "bypass";

        // global
        inline const juce::String outputGain  { "out_gain" };
        inline const juce::String outputPan   { "out_pan" };
        inline const juce::String phaseInvert { "phase_inv" };
        inline const juce::String autoGain    { "auto_gain" };
        inline const juce::String globalBypass{ "bypass" };
        inline const juce::String procMode    { "proc_mode" };
        inline const juce::String lpLength    { "lp_length" };
        inline const juce::String character   { "character" };
        inline const juce::String oversampling{ "oversampling" };

        inline const juce::String rageOn      { "rage_on" };
        inline const juce::String rageLevel   { "rage_level" };
        inline const juce::String rageMix     { "rage_mix" };
        inline const juce::String rageOutput  { "rage_out" };
    }

    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Default frequencies used when a band is created without an explicit position.
    float defaultBandFrequency (int bandIndex);

    // A plain snapshot of one band's parameters (used by DSP, GUI curves and the fitters).
    struct BandParams
    {
        bool used = false;
        FilterType type = FilterType::Bell;
        float freq = 1000.0f;
        float gain = 0.0f;
        float q = 1.0f;
        int slopeIndex = 1;
        StereoMode stereo = StereoMode::Stereo;
        bool dynamic = false;
        float dynRange = 0.0f;
        float threshold = -30.0f;
        float attackMs = 10.0f;
        float releaseMs = 120.0f;
        bool spectral = false;
        bool solo = false;
        bool bypass = false;

        bool isActive() const noexcept { return used && ! bypass; }
        bool typeHasGain() const noexcept
        {
            return type == FilterType::Bell || type == FilterType::LowShelf
                || type == FilterType::HighShelf || type == FilterType::TiltShelf;
        }
        bool typeHasSlope() const noexcept
        {
            return type == FilterType::LowPass || type == FilterType::HighPass
                || type == FilterType::Notch || type == FilterType::BandPass;
        }
    };

    // Cached raw-parameter pointers for one band (lock-free reads on any thread).
    struct BandParamPointers
    {
        std::atomic<float>* used = nullptr;
        std::atomic<float>* type = nullptr;
        std::atomic<float>* freq = nullptr;
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* q = nullptr;
        std::atomic<float>* slope = nullptr;
        std::atomic<float>* stereo = nullptr;
        std::atomic<float>* dyn = nullptr;
        std::atomic<float>* range = nullptr;
        std::atomic<float>* thresh = nullptr;
        std::atomic<float>* attack = nullptr;
        std::atomic<float>* release = nullptr;
        std::atomic<float>* spectral = nullptr;
        std::atomic<float>* solo = nullptr;
        std::atomic<float>* bypass = nullptr;

        void attach (juce::AudioProcessorValueTreeState& state, int bandIndex);
        BandParams read() const noexcept;
    };
}
