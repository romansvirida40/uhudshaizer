#pragma once

#include "CurveFitter.h"
#include "../dsp/Analyzer.h"

namespace uhud
{
    // EQ Match: compares the (captured) spectrum of the current signal with a reference
    // (an audio file or another Uhudshaizer instance) and produces bands that move the current
    // signal toward the reference. Message thread, file analysis on a background thread.
    class EQMatch : private juce::Thread
    {
    public:
        EQMatch();
        ~EQMatch() override;

        // Reference from file (async). onReferenceReady is called on the message thread.
        void loadReferenceFile (const juce::File& f);
        void setReferenceSpectrum (const std::vector<float>& db, const juce::String& name);
        bool hasReference() const noexcept { return ! reference.empty(); }
        const std::vector<float>& getReference() const noexcept { return reference; }
        juce::String getReferenceName() const { return referenceName; }
        bool isLoading() const noexcept { return loading.load(); }

        void setCurrentSpectrum (const std::vector<float>& db) { current = db; }
        const std::vector<float>& getCurrent() const noexcept { return current; }
        bool hasCurrent() const noexcept { return ! current.empty(); }

        float amountPercent = 100.0f;
        int maxBands = 8;
        float smoothingOctaves = 1.0f / 3.0f;

        // difference curve (dB) on Analyzer display points, level-normalised and limited
        std::vector<float> computeMatchCurve() const;
        std::vector<BandParams> computeBands() const;

        std::function<void()> onReferenceReady;
        juce::String lastError;

    private:
        void run() override;

        juce::File pendingFile;
        std::atomic<bool> loading { false };
        std::vector<float> reference, current;
        juce::String referenceName;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    };
}
