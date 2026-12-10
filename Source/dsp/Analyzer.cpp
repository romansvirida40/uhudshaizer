#include "Analyzer.h"
#include "../core/Profile.h"

namespace uhud
{
    static constexpr int kRingSize = 16384;

    Analyzer::Analyzer()
    {
        for (int s = 0; s < NumSources; ++s)
        {
            fifos[(size_t) s] = std::make_unique<SampleFifo> (1 << 16);
            ring[(size_t) s].assign (kRingSize, 0.0f);
            display[(size_t) s].assign (kDisplayPoints, -120.0f);
            peakHold[(size_t) s].assign (kDisplayPoints, -120.0f);
            rawDb[(size_t) s].assign (kDisplayPoints, -120.0f);
            avgPower[(size_t) s].assign (kDisplayPoints, 0.0);
            detectPower[(size_t) s].assign (kDisplayPoints, 0.0);
            pending[(size_t) s].assign (1 << 16, 0.0f);
        }
        startTimerHz (10);     // background rate until an editor opens
        rateHz = 10;
    }

    Analyzer::~Analyzer() { stopTimer(); }

    void Analyzer::prepare (double fs) { sampleRate = fs; }

    float Analyzer::pointToFrequency (int index) noexcept
    {
        return kMinHz * std::pow (kMaxHz / kMinHz, (float) index / (float) (kDisplayPoints - 1));
    }

    float Analyzer::frequencyToPoint (float hz) noexcept
    {
        return std::log (juce::jmax (kMinHz, hz) / kMinHz) / std::log (kMaxHz / kMinHz) * (float) (kDisplayPoints - 1);
    }

    void Analyzer::pushSamples (Source s, const float* const* ch, int numChannels, int numSamples) noexcept
    {
        if (numChannels <= 0 || numSamples <= 0) return;
        // mono sum in chunks (stack buffer, no allocation)
        float buf[256];
        for (int start = 0; start < numSamples; start += 256)
        {
            const int n = juce::jmin (256, numSamples - start);
            for (int i = 0; i < n; ++i)
            {
                float sum = 0.0f;
                for (int c = 0; c < numChannels; ++c) sum += ch[c][start + i];
                buf[i] = sum / (float) numChannels;
            }
            fifos[(size_t) s]->push (buf, n);
        }
    }

    void Analyzer::startAveraging()
    {
        for (auto& a : avgPower) std::fill (a.begin(), a.end(), 0.0);
        averageFrames.fill (0);
        averaging = true;
    }

    void Analyzer::stopAveraging() { averaging = false; }

    std::vector<float> Analyzer::getAverage (Source s) const
    {
        std::vector<float> out ((size_t) kDisplayPoints, -120.0f);
        const int frames = averageFrames[(size_t) s];
        if (frames == 0) return out;
        for (int i = 0; i < kDisplayPoints; ++i)
            out[(size_t) i] = (float) (10.0 * std::log10 (juce::jmax (1.0e-14, avgPower[(size_t) s][(size_t) i] / frames)));
        return out;
    }

    void Analyzer::startDetect()
    {
        if (detectBandHz.empty())
            for (float f = 50.0f; f < 17000.0f; f *= std::exp2 (1.0f / 3.0f))
                detectBandHz.push_back (f);
        for (auto& a : detectBandSum) a.assign (detectBandHz.size(), 0.0);
        for (auto& a : detectBandSq)  a.assign (detectBandHz.size(), 0.0);
        for (auto& a : detectPower) std::fill (a.begin(), a.end(), 0.0);
        detectFrames.fill (0);
        detectSamples.fill (0.0);
        detecting = true;
    }

    std::vector<float> Analyzer::getDetectAverage (Source s) const
    {
        std::vector<float> out ((size_t) kDisplayPoints, -140.0f);
        const int frames = detectFrames[(size_t) s];
        if (frames == 0) return out;
        for (int i = 0; i < kDisplayPoints; ++i)
            out[(size_t) i] = (float) (10.0 * std::log10 (juce::jmax (1.0e-14, detectPower[(size_t) s][(size_t) i] / frames)));
        return out;
    }

    Analyzer::Temporal Analyzer::getDetectTemporal (Source s) const
    {
        Temporal t;
        const int frames = detectFrames[(size_t) s];
        if (frames < 4 || detectBandSum[(size_t) s].size() != detectBandHz.size()) return t;
        t.binHz = detectBinHz;
        for (size_t k = 0; k < detectBandHz.size(); ++k)
        {
            const double m = detectBandSum[(size_t) s][k] / frames;
            const double v = juce::jmax (0.0, detectBandSq[(size_t) s][k] / frames - m * m);
            t.centreHz.push_back (detectBandHz[k]);
            t.meanDb.push_back ((float) m);
            t.stdDb.push_back ((float) std::sqrt (v));
        }
        return t;
    }

    std::vector<Analyzer::Peak> Analyzer::findPeaks (Source s, int maxPeaks) const
    {
        std::vector<Peak> peaks;
        const auto& d = display[(size_t) s];
        const int w = 6;
        for (int i = w; i < kDisplayPoints - w; ++i)
        {
            const float v = d[(size_t) i];
            if (v < -70.0f) continue;
            bool isMax = true;
            float neighbourMin = v;
            for (int j = i - w; j <= i + w && isMax; ++j)
            {
                if (j != i && d[(size_t) j] > v) isMax = false;
                neighbourMin = juce::jmin (neighbourMin, d[(size_t) j]);
            }
            const float f = pointToFrequency (i);
            if (isMax && v - neighbourMin > 6.0f && f >= 20.0f && f <= 20000.0f)
                peaks.push_back ({ f, v });
        }
        std::sort (peaks.begin(), peaks.end(), [] (auto& a, auto& b) { return a.db > b.db; });
        if ((int) peaks.size() > maxPeaks) peaks.resize ((size_t) maxPeaks);
        return peaks;
    }

    void Analyzer::computeSource (int s)
    {
        const int N = 1 << fftOrder;
        auto& r = ring[(size_t) s];

        // last N samples from the ring
        for (int n = 0; n < N; ++n)
            fftData[(size_t) n] = r[(size_t) ((ringPos[(size_t) s] - N + n + kRingSize * 2) % kRingSize)] * window[(size_t) n];
        std::fill (fftData.begin() + N, fftData.end(), 0.0f);
        fft->performFrequencyOnlyForwardTransform (fftData.data(), true);

        const float norm = 2.0f / ((float) N * 0.5f);   // Hann coherent gain 0.5
        const float binHz = (float) sampleRate / (float) N;
        const int numBins = N / 2;

        static constexpr float speeds[] { 0.04f, 0.1f, 0.25f, 0.5f, 0.85f };
        const bool detectThisFrame = detecting && detectFrameHasSignal;

        if (detectThisFrame && detectBandSum[(size_t) s].size() == detectBandHz.size())
        {
            // per-frame level of each 1/3-octave band (many bins each, so the estimate is steady)
            detectBinHz = binHz;
            for (size_t k = 0; k < detectBandHz.size(); ++k)
            {
                const int b0 = juce::jmax (1, (int) std::floor (detectBandHz[k] * 0.8909f / binHz));
                const int b1 = juce::jmin (numBins, (int) std::ceil (detectBandHz[k] * 1.1225f / binHz));
                double e = 0.0;
                for (int b = b0; b <= b1; ++b)
                {
                    const double m = fftData[(size_t) b] * norm;
                    e += m * m;
                }
                const double db = 10.0 * std::log10 (e / juce::jmax (1, b1 - b0 + 1) + 1.0e-14);
                detectBandSum[(size_t) s][k] += db;
                detectBandSq[(size_t) s][k] += db * db;
            }
        }
        const float attack = speeds[juce::jlimit (0, 4, settings.speed)];

        for (int i = 0; i < kDisplayPoints; ++i)
        {
            const float f0 = pointToFrequency (i);
            const float f1 = pointToFrequency (juce::jmin (kDisplayPoints - 1, i + 1));
            const float binA = f0 / binHz, binB = f1 / binHz;

            float mag;
            if (binB - binA < 1.0f)
            {
                // interpolate between bins
                const int b = juce::jlimit (0, numBins - 1, (int) binA);
                const float frac = juce::jlimit (0.0f, 1.0f, binA - (float) b);
                mag = fftData[(size_t) b] * (1.0f - frac) + fftData[(size_t) juce::jmin (numBins, b + 1)] * frac;
            }
            else
            {
                // max over the covered bins
                mag = 0.0f;
                for (int b = (int) binA; b <= juce::jmin (numBins, (int) binB); ++b)
                    mag = juce::jmax (mag, fftData[(size_t) b]);
            }

            if (detectThisFrame)
            {
                // mean power density over the covered bins (or interpolated), so the result is a true average
                double pw = 0.0;
                if (binB - binA < 1.0f)
                {
                    const int b = juce::jlimit (0, numBins - 1, (int) binA);
                    const float frac = juce::jlimit (0.0f, 1.0f, binA - (float) b);
                    const double m0 = fftData[(size_t) b] * norm, m1 = fftData[(size_t) juce::jmin (numBins, b + 1)] * norm;
                    pw = m0 * m0 * (1.0 - frac) + m1 * m1 * frac;
                }
                else
                {
                    int count = 0;
                    for (int b = (int) binA; b <= juce::jmin (numBins, (int) binB); ++b, ++count)
                    {
                        const double m = fftData[(size_t) b] * norm;
                        pw += m * m;
                    }
                    pw /= juce::jmax (1, count);
                }
                detectPower[(size_t) s][(size_t) i] += pw;
            }

            const float db = juce::Decibels::gainToDecibels (mag * norm, -140.0f);
            rawDb[(size_t) s][(size_t) i] = db;

            if (averaging)
                avgPower[(size_t) s][(size_t) i] += std::pow (10.0, db / 10.0);

            if (! settings.enabled || settings.freeze)
                continue;

            const float tilted = db + settings.tiltDbPerOct * std::log2 (f0 / 1000.0f);
            auto& v = display[(size_t) s][(size_t) i];
            v += (tilted > v ? juce::jmin (1.0f, attack * 2.0f) : attack) * (tilted - v);
            auto& ph = peakHold[(size_t) s][(size_t) i];
            ph = juce::jmax (v, ph - 0.6f);
        }
    }

    void Analyzer::timerCallback()
    {
    UHUD_PROF (5);
        const int wantedOrder = 11 + juce::jlimit (0, 3, settings.resolution);
        if (wantedOrder != fftOrder)
        {
            fftOrder = wantedOrder;
            fft = std::make_unique<juce::dsp::FFT> (fftOrder);
            const int N = 1 << fftOrder;
            fftData.assign ((size_t) N * 2, 0.0f);
            window.resize ((size_t) N);
            juce::dsp::WindowingFunction<float>::fillWindowingTables (window.data(), (size_t) N,
                                                                     juce::dsp::WindowingFunction<float>::hann, false);
        }

        bool newData = false;
        for (int s = 0; s < NumSources; ++s)
        {
            auto& tmp = pending[(size_t) s];
            const int got = fifos[(size_t) s]->pull (tmp.data(), (int) tmp.size());
            if (got <= 0) continue;

            auto& r = ring[(size_t) s];
            bool nonSilent = false;
            for (int i = 0; i < got; ++i)
            {
                r[(size_t) ringPos[(size_t) s]] = tmp[(size_t) i];
                ringPos[(size_t) s] = (ringPos[(size_t) s] + 1) % kRingSize;
                nonSilent = nonSilent || std::abs (tmp[(size_t) i]) > 1.0e-6f;
            }
            if (nonSilent) lastInputTime[(size_t) s] = juce::Time::getMillisecondCounterHiRes();

            // DETECT counts only blocks with real signal (above about -70 dBFS RMS)
            detectFrameHasSignal = false;
            if (detecting && nonSilent)
            {
                double e = 0.0;
                for (int i = 0; i < got; ++i) e += (double) tmp[(size_t) i] * tmp[(size_t) i];
                detectFrameHasSignal = e / got > 1.0e-7;
            }

            const bool displayOn = settings.enabled && ! settings.freeze;
            if (! displayOn && ! averaging && ! detectFrameHasSignal)
                continue;

            computeSource (s);
            if (averaging) ++averageFrames[(size_t) s];
            if (detectFrameHasSignal)
            {
                ++detectFrames[(size_t) s];
                detectSamples[(size_t) s] += got;
            }
            newData = newData || displayOn;
        }

        if (newData) ++frameCounter;
        if (newData && onNewData)
            onNewData();
    }
}
