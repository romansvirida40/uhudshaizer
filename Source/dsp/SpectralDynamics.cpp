#include "SpectralDynamics.h"

namespace uhud
{
    void SpectralDynamics::prepare (double fs)
    {
        sampleRate = fs;
        window.resize (kFftSize);
        for (int n = 0; n < kFftSize; ++n)
            window[(size_t) n] = std::sqrt (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) kFftSize));

        weights.assign ((size_t) kNumBands * kBins, 0.0f);
        atkCoef.assign (kNumBands, 0.0f);
        relCoef.assign (kNumBands, 0.0f);
        frame.assign ((size_t) kFftSize * 2, 0.0f);
        scFrame.assign ((size_t) kFftSize * 2, 0.0f);
        scLevelDb.assign ((size_t) kBins, -120.0f);
        for (int c = 0; c < 2; ++c)
        {
            inFifo[c].assign (kFftSize, 0.0f);
            scFifo[c].assign (kFftSize, 0.0f);
            outAccum[c].assign ((size_t) kFftSize * 2, 0.0f);
            envDb[c].assign ((size_t) kNumBands * kBins, -120.0f);
        }
        weightsDirty = true;
        reset();
    }

    void SpectralDynamics::reset() noexcept
    {
        for (int c = 0; c < 2; ++c)
        {
            std::fill (inFifo[c].begin(), inFifo[c].end(), 0.0f);
            std::fill (scFifo[c].begin(), scFifo[c].end(), 0.0f);
            std::fill (outAccum[c].begin(), outAccum[c].end(), 0.0f);
            std::fill (envDb[c].begin(), envDb[c].end(), -120.0f);
        }
        writePos = 0;
        hopCounter = 0;
        sampleCounter = 0;
    }

    bool SpectralDynamics::setBandParams (const std::array<BandParams, kNumBands>& params) noexcept
    {
        int n = 0;
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto& p = params[(size_t) b];
            const bool on = p.isActive() && p.dynamic && p.spectral && p.typeHasGain();
            const auto& old = bands[(size_t) b];
            if (on && (old.freq != p.freq || old.q != p.q || old.type != p.type
                       || ! (old.isActive() && old.dynamic && old.spectral)))
                weightsDirty = true;
            bands[(size_t) b] = p;
            if (on) activeList[(size_t) n++] = b;
            else    activity[(size_t) b].store (0.0f, std::memory_order_relaxed);
        }
        numActive = n;

        const double frameRate = sampleRate / kHop;
        for (int i = 0; i < numActive; ++i)
        {
            const auto& p = bands[(size_t) activeList[(size_t) i]];
            atkCoef[(size_t) i] = (float) (1.0 - std::exp (-1.0 / (juce::jmax (0.1, (double) p.attackMs) * 0.001 * frameRate)));
            relCoef[(size_t) i] = (float) (1.0 - std::exp (-1.0 / (juce::jmax (1.0, (double) p.releaseMs) * 0.001 * frameRate)));
        }

        if (weightsDirty && numActive > 0)
            rebuildWeights();

        return numActive > 0;
    }

    void SpectralDynamics::rebuildWeights() noexcept
    {
        // weight = band shape, normalised 0..1 (a +12 dB version of the band, divided by 12)
        for (int i = 0; i < numActive; ++i)
        {
            BandParams p = bands[(size_t) activeList[(size_t) i]];
            if (! p.typeHasGain()) { p.type = FilterType::Bell; }
            if (p.type == FilterType::TiltShelf) p.type = FilterType::HighShelf;
            const auto d = FilterMath::design (p, 12.0f, sampleRate);
            auto* w = weights.data() + (size_t) i * kBins;
            for (int k = 0; k < kBins; ++k)
            {
                const double f = juce::jmax (1.0, (double) k * sampleRate / kFftSize);
                const double db = juce::Decibels::gainToDecibels (FilterMath::magnitude (d, f, sampleRate, false), -100.0);
                w[k] = (float) juce::jlimit (0.0, 1.0, db / 12.0);
            }
        }
        weightsDirty = false;
    }

    void SpectralDynamics::processFrame (int ch, bool haveSc) noexcept
    {
        const float ampNorm = 2.0f / ((float) kFftSize * 0.6366f);   // sum(sqrt-hann) = N * 2/pi

        if (haveSc)
        {
            for (int n = 0; n < kFftSize; ++n)
                scFrame[(size_t) n] = scFifo[ch][(size_t) ((writePos + n) % kFftSize)] * window[(size_t) n];
            std::fill (scFrame.begin() + kFftSize, scFrame.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (scFrame.data(), true);
            for (int k = 0; k < kBins; ++k)
                scLevelDb[(size_t) k] = juce::Decibels::gainToDecibels (scFrame[(size_t) k] * ampNorm, -120.0f);
        }

        // gather the last kFftSize samples, windowed
        for (int n = 0; n < kFftSize; ++n)
            frame[(size_t) n] = inFifo[ch][(size_t) ((writePos + n) % kFftSize)] * window[(size_t) n];
        std::fill (frame.begin() + kFftSize, frame.end(), 0.0f);
        fft.performRealOnlyForwardTransform (frame.data(), true);

        for (int k = 0; k < kBins; ++k)
        {
            const float re = frame[(size_t) k * 2], im = frame[(size_t) k * 2 + 1];
            const float mag = std::sqrt (re * re + im * im) * ampNorm;
            const float levelDb = juce::Decibels::gainToDecibels (mag, -120.0f);

            float gainDb = 0.0f;
            for (int i = 0; i < numActive; ++i)
            {
                const auto& p = bands[(size_t) activeList[(size_t) i]];
                if ((p.stereo == StereoMode::Left && ch == 1) || (p.stereo == StereoMode::Right && ch == 0))
                    continue;
                const float w = weights[(size_t) i * kBins + (size_t) k];
                if (w < 0.01f) continue;

                const float detDb = (haveSc && p.extSidechain) ? scLevelDb[(size_t) k] : levelDb;
                float& env = envDb[ch][(size_t) i * kBins + (size_t) k];
                env += (detDb > env ? atkCoef[(size_t) i] : relCoef[(size_t) i]) * (detDb - env);

                gainDb += p.dynamicOffsetDb (env) * w;
            }

            const float gain = juce::Decibels::decibelsToGain (juce::jlimit (-60.0f, 30.0f, gainDb));
            frame[(size_t) k * 2] = re * gain;
            frame[(size_t) k * 2 + 1] = im * gain;
        }

        fft.performRealOnlyInverseTransform (frame.data());

        // overlap-add (sqrt-Hann^2 = Hann; Hann at 75 % overlap sums to 2)
        const float olaNorm = 0.5f;
        const int base = (int) (sampleCounter % (kFftSize * 2));
        for (int n = 0; n < kFftSize; ++n)
        {
            const int idx = (base + 1 + n) % (kFftSize * 2);
            outAccum[ch][(size_t) idx] += frame[(size_t) n] * window[(size_t) n] * olaNorm;
        }
    }

    void SpectralDynamics::process (float* const* ch, int numChannels, int numSamples,
                                    const float* const* sc, int scChannels) noexcept
    {
        bool anyScBand = false;
        for (int i = 0; i < numActive; ++i) anyScBand = anyScBand || bands[(size_t) activeList[(size_t) i]].extSidechain;
        const bool haveSc = anyScBand && sc != nullptr && scChannels > 0;
        numChannels = juce::jlimit (1, 2, numChannels);
        const int accLen = kFftSize * 2;

        for (int i = 0; i < numSamples; ++i)
        {
            const int readIdx = (int) (sampleCounter % accLen);
            for (int c = 0; c < numChannels; ++c)
            {
                inFifo[c][(size_t) writePos] = ch[c][i];
                if (haveSc) scFifo[c][(size_t) writePos] = sc[juce::jmin (c, scChannels - 1)][i];
                ch[c][i] = outAccum[c][(size_t) readIdx];
                outAccum[c][(size_t) readIdx] = 0.0f;
            }
            writePos = (writePos + 1) % kFftSize;

            if (++hopCounter == kHop)
            {
                hopCounter = 0;
                for (int c = 0; c < numChannels; ++c)
                    processFrame (c, haveSc);

                // GUI activity: mean applied gain in each band's region
                for (int b = 0; b < numActive; ++b)
                {
                    float sum = 0.0f, wsum = 0.0f;
                    const auto& p = bands[(size_t) activeList[(size_t) b]];
                    for (int k = 1; k < kBins; k += 4)
                    {
                        const float w = weights[(size_t) b * kBins + (size_t) k];
                        if (w < 0.3f) continue;
                        const float env = envDb[0][(size_t) b * kBins + (size_t) k];
                        sum += p.dynamicOffsetDb (env) * w; wsum += w;
                    }
                    activity[(size_t) activeList[(size_t) b]].store (wsum > 0.0f ? sum / wsum : 0.0f, std::memory_order_relaxed);
                }
            }
            ++sampleCounter;
        }
    }
}
