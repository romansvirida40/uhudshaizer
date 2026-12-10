#pragma once

#include <JuceHeader.h>
#include "Parameters.h"
#include "dsp/EQEngine.h"
#include "dsp/LinearPhaseEQ.h"
#include "dsp/SpectralDynamics.h"
#include "dsp/RageEngine.h"
#include "dsp/Analyzer.h"
#include "core/MidiLearn.h"
#include "core/InstanceRegistry.h"
#include "core/PresetManager.h"
#include "core/EQMatch.h"

class UhudshaizerAudioProcessor : public juce::AudioProcessor,
                                  private juce::Timer
{
public:
    UhudshaizerAudioProcessor();
    ~UhudshaizerAudioProcessor() override;

    // ---- AudioProcessor ----
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Uhudshaizer Pro"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return presets.getCurrentPresetName(); }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;
    void updateTrackProperties (const TrackProperties& properties) override;

    // ---- public model (message thread) ----
    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    uhud::Analyzer analyzer;
    uhud::MidiLearn midiLearn { *this };
    uhud::PresetManager presets { apvts };
    uhud::EQMatch eqMatch;
    uhud::SharedInstanceRegistry registry;

    std::array<uhud::BandParams, uhud::kNumBands> readBandParams() const noexcept;
    float getDynamicGainDb (int band) const noexcept;
    double getCurrentSampleRate() const noexcept { return currentSampleRate; }
    uhud::ProcessingMode getActiveProcessingMode() const noexcept { return (uhud::ProcessingMode) activeConfig.procMode; }

    // EQ curve as the plugin applies it (used by GUI and instance list), dB at frequency f.
    double getTotalResponseDb (const std::array<uhud::BandParams, uhud::kNumBands>& p, double f, int channel /*0=L,1=R*/) const;

    // Band helpers (message thread)
    int findFreeBand() const;
    int createBand (uhud::FilterType type, float freq, float gain, float q);
    void deleteBand (int band);
    void setBandParam (int band, const char* suffix, float plainValue);
    void applyBands (const std::vector<uhud::BandParams>& bands, bool replaceExisting);
    juce::String bandToString (int band) const;
    bool bandFromString (int band, const juce::String& s);
    int duplicateBand (int band);
    static void migrateState (juce::ValueTree& tree);
    void copyAllBandsTo (UhudshaizerAudioProcessor& other) const;
    void sortBandsByFrequency();

    // A / B
    bool isStateB() const noexcept { return currentSlotB; }
    void switchAB();
    void copyCurrentToOther();

    // UI / misc settings persisted in the project
    juce::ValueTree uiSettings { "UISettings" };

    // meters (linear peak, decayed by GUI)
    std::atomic<float> inputPeak[2] {}, outputPeak[2] {};
    std::atomic<float> autoGainDb { 0.0f };
    std::atomic<float> rageAmountNow { 20.0f };       // effective amount (random mode) for the GUI
    std::atomic<int> analyzerChannelView { 0 };       // 0 stereo, 1 mid, 2 side

    int getInstanceId() const noexcept { return instanceId; }
    juce::String getInstanceName() const { return instanceName; }

private:
    void timerCallback() override;
    void updateAutoGain (const std::array<uhud::BandParams, uhud::kNumBands>& p, bool bandsChanged);
    void publishInstance (const std::array<uhud::BandParams, uhud::kNumBands>& p, bool curveChanged);

    struct Config
    {
        int procMode = 0, lpLength = 1, osIndex = 2;
        bool spectral = false;
        bool operator!= (const Config& o) const noexcept
        {
            return procMode != o.procMode || lpLength != o.lpLength || osIndex != o.osIndex || spectral != o.spectral;
        }
    };
    int computeLatency (const Config& c) const noexcept;
    void applyConfig (const Config& c) noexcept;

    std::array<uhud::BandParamPointers, uhud::kNumBands> bandPtrs;
    std::atomic<float>* pOutGain = nullptr; std::atomic<float>* pPan = nullptr; std::atomic<float>* pPhase = nullptr;
    std::atomic<float>* pAutoGain = nullptr; std::atomic<float>* pBypass = nullptr; std::atomic<float>* pMode = nullptr;
    std::atomic<float>* pLpLength = nullptr; std::atomic<float>* pCharacter = nullptr; std::atomic<float>* pOversampling = nullptr;
    std::atomic<float>* pRageOn = nullptr; std::atomic<float>* pRageAmount = nullptr; std::atomic<float>* pRageMix = nullptr;
    std::atomic<float>* pRageRandom = nullptr; std::atomic<float>* pMix = nullptr; std::atomic<float>* pWidth = nullptr;
    std::atomic<float>* pDelta = nullptr; std::atomic<float>* pBellShape = nullptr;
    std::atomic<float>* pRageOut = nullptr;

    // DSP
    uhud::IIREQEngine iirEQ, naturalEQ;
    std::unique_ptr<juce::dsp::Oversampling<float>> naturalOS, sidechainOS;
    uhud::LinearPhaseEQ linearEQ;
    uhud::IIREQEngine lpDynamicEQ;          // dynamic part of bands in Linear Phase mode
    bool lpDynamicActive = false;
    uhud::SpectralDynamics spectral;
    uhud::RageEngine rage;

    Config activeConfig, pendingConfig;
    enum class Transition { None, FadingOut, WaitingReady, FadingIn } transition = Transition::None;
    int reportedLatency = 0;
    int primeSamplesLeft = 0;   // mute while a freshly reset pipeline fills up

    juce::SmoothedValue<float> outGainL, outGainR, bypassMix;
    float lastPhaseSign = 1.0f;
    juce::SmoothedValue<float> phaseSign, mixSmooth, widthSmooth, deltaSmooth;
    std::vector<float> sideScratch, transitionGain;
    std::atomic<double> inPower { 0.0 }, outPower { 0.0 };
    double smoothedIn = 0.0, smoothedOut = 0.0;
    juce::Random randomGen;
    float randomAmount = 50.0f;
    juce::int64 lastRandomBeat = -1;
    int randomSamplesLeft = 0;
    void pushAnalyzer (uhud::Analyzer::Source, float* const* ch, int nCh, int n, int view) noexcept;

    // dry delay line for bypass (latency compensated)
    juce::AudioBuffer<float> dryDelay;
    int dryWritePos = 0;
    juce::AudioBuffer<float> dryScratch;

    double currentSampleRate = 44100.0;
    int maxBlock = 512;

    // A/B
    juce::ValueTree otherSlotState;
    bool currentSlotB = false;

    int instanceId = 0;
    juce::String instanceName, pendingTrackName;
    juce::SpinLock nameLock;
    int timerTicks = 0;
    std::vector<float> timerBandKey, publishedCurve;
    float silentAutoGain = 0.0f;
    bool silentAutoGainValid = false, publishCurveDirty = true;
    std::atomic<bool> forceTimerRefresh { true };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UhudshaizerAudioProcessor)
};
