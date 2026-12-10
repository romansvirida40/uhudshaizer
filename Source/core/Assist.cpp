#include "Assist.h"
#include "CurveFitter.h"

namespace uhud::Assist
{
    static std::vector<float> displayFreqs()
    {
        std::vector<float> f ((size_t) Analyzer::kDisplayPoints);
        for (int i = 0; i < Analyzer::kDisplayPoints; ++i) f[(size_t) i] = Analyzer::pointToFrequency (i);
        return f;
    }

    std::vector<Resonance> findResonances (const std::vector<float>& spec, int maxCount, float minExcess)
    {
        std::vector<Resonance> out;
        if ((int) spec.size() != Analyzer::kDisplayPoints) return out;
        const auto freqs = displayFreqs();
        const auto smooth = CurveFitter::smoothOctave (freqs, spec, 1.0f / 2.0f);
        const float maxLevel = *std::max_element (spec.begin(), spec.end());

        for (int i = 3; i < Analyzer::kDisplayPoints - 3; ++i)
        {
            const float f = freqs[(size_t) i];
            if (f < 40.0f || f > 16000.0f) continue;
            const float v = spec[(size_t) i];
            if (v < maxLevel - 50.0f) continue;                 // ignore the noise floor
            bool isMax = true;
            for (int j = i - 3; j <= i + 3 && isMax; ++j)
                if (j != i && spec[(size_t) j] > v) isMax = false;
            const float excess = v - smooth[(size_t) i];
            if (isMax && excess >= minExcess)
                out.push_back ({ f, excess, v });
        }
        std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.excessDb > b.excessDb; });
        // keep peaks at least 1/3 octave apart
        std::vector<Resonance> spaced;
        for (auto& r : out)
        {
            bool close = false;
            for (auto& s : spaced) close = close || std::abs (std::log2 (r.freq / s.freq)) < 1.0f / 3.0f;
            if (! close) spaced.push_back (r);
            if ((int) spaced.size() >= maxCount) break;
        }
        return spaced;
    }

    BandParams fixForResonance (const Resonance& r)
    {
        BandParams b;
        b.used = true;
        b.type = FilterType::Bell;
        b.freq = r.freq;
        b.gain = 0.0f;
        b.q = 6.0f;
        b.dynamic = true;
        b.dynRange = -juce::jlimit (3.0f, 12.0f, r.excessDb);
        b.threshold = juce::jlimit (-80.0f, -6.0f, r.levelDb - 6.0f);
        b.attackMs = 5.0f;
        b.releaseMs = 80.0f;
        b.ratio = 4.0f;
        return b;
    }

    const juce::StringArray& profileNames()
    {
        static const juce::StringArray s { "Balanced mix (pink)", "Modern pop / hip-hop", "Bright & airy",
                                           "Warm & dark", "Vocal presence", "Bass focus" };
        return s;
    }

    std::vector<float> profileCurve (int index)
    {
        // Our analyzer shows white noise flat, so a "balanced" spectrum falls ~3 dB/oct.
        const auto freqs = displayFreqs();
        std::vector<float> c (freqs.size());
        auto bump = [] (float f, float centre, float octWidth, float db)
        {
            const float d = std::log2 (f / centre) / octWidth;
            return db * std::exp (-d * d);
        };
        for (size_t i = 0; i < freqs.size(); ++i)
        {
            const float f = freqs[i];
            const float oct = std::log2 (f / 1000.0f);
            float v = -3.0f * oct;
            switch (index)
            {
                case 1: v = -3.5f * oct + bump (f, 60.0f, 1.0f, 4.0f) + bump (f, 12000.0f, 1.2f, 2.0f) - bump (f, 350.0f, 1.0f, 2.0f); break;
                case 2: v = -2.2f * oct + bump (f, 10000.0f, 1.5f, 3.0f); break;
                case 3: v = -4.2f * oct + bump (f, 200.0f, 1.5f, 2.0f) - bump (f, 8000.0f, 1.5f, 2.0f); break;
                case 4: v = -3.0f * oct + bump (f, 3000.0f, 1.0f, 3.5f) - bump (f, 300.0f, 0.8f, 3.0f) - bump (f, 60.0f, 1.0f, 6.0f); break;
                case 5: v = -5.0f * oct + bump (f, 80.0f, 1.0f, 4.0f) - bump (f, 6000.0f, 1.5f, 6.0f); break;
                default: break;
            }
            c[i] = v;
        }
        return c;
    }

    std::vector<BandParams> unmask (const std::vector<float>& mine, const std::vector<float>& other, int maxBands)
    {
        std::vector<BandParams> out;
        if ((int) mine.size() != Analyzer::kDisplayPoints || (int) other.size() != Analyzer::kDisplayPoints) return out;
        const auto freqs = displayFreqs();
        const auto m = CurveFitter::smoothOctave (freqs, mine, 1.0f / 3.0f);
        const auto o = CurveFitter::smoothOctave (freqs, other, 1.0f / 3.0f);
        const float mMax = *std::max_element (m.begin(), m.end()), oMax = *std::max_element (o.begin(), o.end());

        // score: where the other signal is near its strongest AND ours is also present
        std::vector<float> score (freqs.size(), 0.0f);
        for (size_t i = 0; i < freqs.size(); ++i)
        {
            if (freqs[i] < 30.0f || freqs[i] > 16000.0f) continue;
            const float oRel = o[i] - oMax, mRel = m[i] - mMax;
            score[i] = juce::jmax (0.0f, 18.0f + oRel) * juce::jmax (0.0f, 30.0f + mRel) / (18.0f * 30.0f);
        }
        for (int n = 0; n < maxBands; ++n)
        {
            const auto it = std::max_element (score.begin(), score.end());
            if (*it < 0.25f) break;
            const size_t idx = (size_t) (it - score.begin());
            BandParams b;
            b.used = true;
            b.type = FilterType::Bell;
            b.freq = freqs[idx];
            b.gain = -juce::jlimit (1.5f, 4.5f, 4.5f * *it);
            b.q = 1.4f;
            out.push_back (b);
            for (size_t j = 0; j < freqs.size(); ++j)                 // suppress one octave around it
                if (std::abs (std::log2 (freqs[j] / freqs[idx])) < 0.5f) score[j] = 0.0f;
        }
        return out;
    }
}
