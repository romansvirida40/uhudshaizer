#include "EQMatch.h"

namespace uhud
{
    EQMatch::EQMatch() : juce::Thread ("Uhudshaizer EQ Match") {}

    EQMatch::~EQMatch() { alive->store (false); stopThread (4000); }

    void EQMatch::loadReferenceFile (const juce::File& f)
    {
        if (isThreadRunning()) stopThread (4000);
        pendingFile = f;
        lastError.clear();
        loading = true;
        startThread (juce::Thread::Priority::low);
    }

    void EQMatch::setReferenceSpectrum (const std::vector<float>& db, const juce::String& name)
    {
        reference = db;
        referenceName = name;
    }

    void EQMatch::run()
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (pendingFile));

        std::vector<float> result;
        juce::String error;

        if (reader == nullptr)
        {
            error = "Unsupported or unreadable file";
        }
        else
        {
            constexpr int order = 13, N = 1 << order;
            juce::dsp::FFT fft (order);
            std::vector<float> window ((size_t) N), data ((size_t) N * 2);
            juce::dsp::WindowingFunction<float>::fillWindowingTables (window.data(), (size_t) N,
                                                                     juce::dsp::WindowingFunction<float>::hann, false);
            const int numCh = (int) juce::jmin (2u, reader->numChannels);
            juce::AudioBuffer<float> buf (numCh, N);
            std::vector<double> power ((size_t) N / 2 + 1, 0.0);
            int frames = 0;

            const juce::int64 maxSamples = juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 600.0));
            for (juce::int64 pos = 0; pos + N <= maxSamples && ! threadShouldExit(); pos += N / 2)
            {
                reader->read (&buf, 0, N, pos, true, numCh > 1);
                double energy = 0.0;
                for (int n = 0; n < N; ++n)
                {
                    float s = 0.0f;
                    for (int c = 0; c < numCh; ++c) s += buf.getSample (c, n);
                    s /= (float) numCh;
                    energy += s * s;
                    data[(size_t) n] = s * window[(size_t) n];
                }
                if (energy / N < 1.0e-9) continue;   // skip silence
                std::fill (data.begin() + N, data.end(), 0.0f);
                fft.performFrequencyOnlyForwardTransform (data.data(), true);
                for (int k = 0; k <= N / 2; ++k)
                {
                    const double m = data[(size_t) k] * 4.0 / N;
                    power[(size_t) k] += m * m;
                }
                ++frames;
            }

            if (frames == 0)
            {
                error = "File is silent or too short";
            }
            else
            {
                result.resize (Analyzer::kDisplayPoints);
                const double binHz = reader->sampleRate / N;
                for (int i = 0; i < Analyzer::kDisplayPoints; ++i)
                {
                    const double f = Analyzer::pointToFrequency (i);
                    const double fb = f / binHz;
                    const int b = juce::jlimit (0, N / 2 - 1, (int) fb);
                    const double frac = juce::jlimit (0.0, 1.0, fb - b);
                    const double p = (power[(size_t) b] * (1.0 - frac) + power[(size_t) b + 1] * frac) / frames;
                    result[(size_t) i] = (float) (10.0 * std::log10 (juce::jmax (1.0e-14, p)));
                }
            }
        }

        const auto name = pendingFile.getFileName();
        juce::MessageManager::callAsync ([this, aliveFlag = alive, result, error, name]
        {
            if (! aliveFlag->load()) return;
            loading = false;
            lastError = error;
            if (error.isEmpty())
            {
                reference = result;
                referenceName = name;
            }
            if (onReferenceReady) onReferenceReady();
        });
    }

    std::vector<float> EQMatch::computeMatchCurve() const
    {
        std::vector<float> diff;
        if (reference.empty() || current.empty()) return diff;

        std::vector<float> freqs ((size_t) Analyzer::kDisplayPoints);
        for (int i = 0; i < Analyzer::kDisplayPoints; ++i) freqs[(size_t) i] = Analyzer::pointToFrequency (i);

        const auto ref = CurveFitter::smoothOctave (freqs, reference, smoothingOctaves);
        const auto cur = CurveFitter::smoothOctave (freqs, current, smoothingOctaves);

        diff.resize (freqs.size());
        double mean = 0.0; int count = 0;
        for (size_t i = 0; i < freqs.size(); ++i)
        {
            diff[i] = ref[i] - cur[i];
            if (freqs[i] >= 100.0f && freqs[i] <= 10000.0f) { mean += diff[i]; ++count; }
        }
        mean = count > 0 ? mean / count : 0.0;

        const float amount = juce::jlimit (0.0f, 1.0f, amountPercent * 0.01f);
        for (size_t i = 0; i < freqs.size(); ++i)
        {
            float v = (float) (diff[i] - mean);
            // fade out at the extremes, where the spectra are unreliable
            const float f = freqs[i];
            float edge = 1.0f;
            if (f < 30.0f) edge = juce::jlimit (0.0f, 1.0f, (f - 15.0f) / 15.0f);
            if (f > 16000.0f) edge = juce::jlimit (0.0f, 1.0f, (20000.0f - f) / 4000.0f);
            // ignore regions where neither signal has energy
            if (cur[i] < -100.0f && ref[i] < -100.0f) edge = 0.0f;
            diff[i] = juce::jlimit (-12.0f, 12.0f, v * amount * edge);
        }
        return diff;
    }

    std::vector<BandParams> EQMatch::computeBands() const
    {
        const auto target = computeMatchCurve();
        if (target.empty()) return {};
        std::vector<float> freqs ((size_t) Analyzer::kDisplayPoints);
        for (int i = 0; i < Analyzer::kDisplayPoints; ++i) freqs[(size_t) i] = Analyzer::pointToFrequency (i);
        CurveFitter::Options o;
        o.maxBands = juce::jlimit (1, kNumBands, maxBands);
        o.toleranceDb = 0.5f;
        return CurveFitter::fit (freqs, target, o);
    }
}
