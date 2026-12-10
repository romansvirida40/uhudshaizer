#pragma once

#include <JuceHeader.h>
#include <array>

namespace uhud
{
    // Lock-free single-producer / single-consumer sample FIFO (audio thread -> message thread).
    class SampleFifo
    {
    public:
        explicit SampleFifo (int capacity = 1 << 15) : fifo (capacity), data ((size_t) capacity, 0.0f) {}

        void push (const float* samples, int n) noexcept
        {
            int s1, n1, s2, n2;
            fifo.prepareToWrite (n, s1, n1, s2, n2);
            if (n1 > 0) std::copy (samples, samples + n1, data.begin() + s1);
            if (n2 > 0) std::copy (samples + n1, samples + n1 + n2, data.begin() + s2);
            fifo.finishedWrite (n1 + n2);
        }

        int pull (float* dest, int maxN) noexcept
        {
            int s1, n1, s2, n2;
            fifo.prepareToRead (maxN, s1, n1, s2, n2);
            if (n1 > 0) std::copy (data.begin() + s1, data.begin() + s1 + n1, dest);
            if (n2 > 0) std::copy (data.begin() + s2, data.begin() + s2 + n2, dest + n1);
            fifo.finishedRead (n1 + n2);
            return n1 + n2;
        }

        int available() const noexcept { return fifo.getNumReady(); }

    private:
        juce::AbstractFifo fifo;
        std::vector<float> data;
    };

    // Spectrum analyser, computed on the message thread from the FIFOs filled by the audio thread.
    //   sources: Pre-EQ input, Post-EQ output, external Sidechain
    //   options: resolution (FFT size), speed (decay), tilt (dB/oct around 1 kHz), freeze, off
    // Also keeps a long-term average of the pre / post spectra for EQ Match.
    class Analyzer : private juce::Timer
    {
    public:
        enum Source { Pre = 0, Post, Sidechain, NumSources };

        static constexpr int kDisplayPoints = 512;     // log-spaced 10 Hz .. 30 kHz
        static constexpr float kMinHz = 10.0f, kMaxHz = 30000.0f;

        Analyzer();
        ~Analyzer() override;

        void prepare (double sampleRate);

        // audio thread
        void pushSamples (Source s, const float* const* channels, int numChannels, int numSamples) noexcept;

        // message thread
        struct Settings
        {
            bool enabled = true;
            bool showPre = true, showPost = true, showSidechain = false;
            int resolution = 1;      // 0: 2048, 1: 4096, 2: 8192, 3: 16384
            int speed = 2;           // 0 very slow .. 4 very fast
            float tiltDbPerOct = 4.5f;
            bool freeze = false;
        };
        Settings settings;

        // Display data (dB, tilt applied), kDisplayPoints log-spaced points. Valid on message thread.
        const std::vector<float>& getSpectrum (Source s) const noexcept { return display[(size_t) s]; }
        const std::vector<float>& getPeakHold (Source s) const noexcept { return peakHold[(size_t) s]; }
        static float pointToFrequency (int index) noexcept;
        static float frequencyToPoint (float hz) noexcept;

        // Long-term average for EQ Match (no tilt, dB).
        void startAveraging();
        void stopAveraging();
        bool isAveraging() const noexcept { return averaging; }
        std::vector<float> getAverage (Source s) const;     // kDisplayPoints, dB
        int getAverageFrames (Source s) const noexcept { return averageFrames[(size_t) s]; }

        // Long-term average for DETECT: mean power density per display point (white noise reads flat),
        // counted only while there is real signal. Independent from EQ Match averaging, freeze and display.
        void startDetect();
        void stopDetect() { detecting = false; }
        bool isDetecting() const noexcept { return detecting; }
        double getDetectSeconds (Source s) const noexcept { return detectSamples[(size_t) s] / sampleRate; }
        std::vector<float> getDetectAverage (Source s) const;    // kDisplayPoints, dB

        // How each 1/3-octave band's level moves over time while listening (for problems that come and go:
        // sibilance, harsh flashes). meanDb/stdDb are statistics of the per-frame band level.
        struct Temporal
        {
            std::vector<float> centreHz, meanDb, stdDb;
            float binHz = 10.0f;
            bool valid() const noexcept { return ! centreHz.empty() && meanDb.size() == centreHz.size(); }
        };
        Temporal getDetectTemporal (Source s) const;

        // Detected prominent peaks of the selected spectrum (for Spectrum Grab).
        struct Peak { float freq; float db; };
        std::vector<Peak> findPeaks (Source s, int maxPeaks) const;

        bool hasSignal (Source s) const noexcept { return lastInputTime[(size_t) s] > juce::Time::getMillisecondCounterHiRes() - 400.0; }

        std::function<void()> onNewData;

        // increments whenever the display spectra changed (the GUI repaints only then)
        juce::uint32 getFrameCounter() const noexcept { return frameCounter; }
        // 30 Hz while a window is open, slower in the background (Instance List thumbnails still update)
        void setUpdateRate (int hz) { if (hz != rateHz) { rateHz = hz; startTimerHz (hz); } }

    private:
        void timerCallback() override;
        void computeSource (int s);

        double sampleRate = 44100.0;
        std::array<std::unique_ptr<SampleFifo>, NumSources> fifos;
        std::array<std::vector<float>, NumSources> ring;
        std::array<int, NumSources> ringPos {};
        std::array<double, NumSources> lastInputTime {};

        std::unique_ptr<juce::dsp::FFT> fft;
        int fftOrder = 0;
        std::vector<float> fftData, window, scratch;

        std::array<std::vector<float>, NumSources> display, peakHold, rawDb;
        std::array<std::vector<double>, NumSources> avgPower;
        bool averaging = false;
        std::array<std::vector<double>, NumSources> detectPower;
        std::array<int, NumSources> detectFrames {};
        std::array<double, NumSources> detectSamples {};
        std::array<std::vector<double>, NumSources> detectBandSum, detectBandSq;
        std::vector<float> detectBandHz;
        float detectBinHz = 10.0f;
        bool detecting = false, detectFrameHasSignal = false;
        juce::uint32 frameCounter = 0;
        int rateHz = 30;
        std::array<int, NumSources> averageFrames {};

        std::array<std::vector<float>, NumSources> pending;   // scratch per source, preallocated
    };
}
