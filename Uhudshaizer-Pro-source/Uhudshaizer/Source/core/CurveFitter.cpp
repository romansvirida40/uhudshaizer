#include "CurveFitter.h"

namespace uhud::CurveFitter
{
    std::vector<float> smoothOctave (const std::vector<float>& freqs, const std::vector<float>& db, float fraction)
    {
        const size_t n = freqs.size();
        std::vector<float> out (n, 0.0f);
        const float halfWidth = std::pow (2.0f, fraction * 0.5f);
        for (size_t i = 0; i < n; ++i)
        {
            const float lo = freqs[i] / halfWidth, hi = freqs[i] * halfWidth;
            double sum = 0.0; int count = 0;
            for (size_t j = 0; j < n; ++j)
                if (freqs[j] >= lo && freqs[j] <= hi) { sum += db[j]; ++count; }
            out[i] = count > 0 ? (float) (sum / count) : db[i];
        }
        return out;
    }

    static std::vector<float> responseDb (const BandParams& p, const std::vector<float>& freqs)
    {
        std::vector<float> r (freqs.size());
        const auto d = FilterMath::design (p, p.gain, 192000.0);
        for (size_t i = 0; i < freqs.size(); ++i)
            r[i] = (float) juce::Decibels::gainToDecibels (FilterMath::magnitude (d, freqs[i], 192000.0, true), -100.0);
        return r;
    }

    std::vector<BandParams> fit (const std::vector<float>& freqs, const std::vector<float>& target, const Options& o)
    {
        std::vector<BandParams> result;
        const size_t n = freqs.size();
        if (n < 8 || target.size() != n) return result;

        std::vector<float> residual = target;

        size_t iLo = 0, iHi = n - 1;
        while (iLo < n && freqs[iLo] < o.minHz) ++iLo;
        while (iHi > 0 && freqs[iHi] > o.maxHz) --iHi;
        if (iHi <= iLo + 4) return result;

        for (int iter = 0; iter < o.maxBands * 2 && (int) result.size() < o.maxBands; ++iter)
        {
            // largest deviation (lightly smoothed to avoid fitting noise)
            size_t peak = iLo;
            float best = 0.0f;
            for (size_t i = iLo; i <= iHi; ++i)
            {
                const float v = std::abs (residual[i]);
                if (v > best) { best = v; peak = i; }
            }
            if (best < o.toleranceDb) break;

            const float g = residual[peak];
            const float halfLevel = std::abs (g) * 0.5f;

            size_t left = peak, right = peak;
            while (left > iLo && std::abs (residual[left]) > halfLevel && (residual[left] > 0) == (g > 0)) --left;
            while (right < iHi && std::abs (residual[right]) > halfLevel && (residual[right] > 0) == (g > 0)) ++right;

            BandParams b;
            b.used = true;
            b.freq = freqs[peak];
            b.gain = juce::jlimit (-24.0f, 24.0f, g);

            const bool touchesLow  = left <= iLo + 1;
            const bool touchesHigh = right >= iHi - 1;

            if (o.allowShelves && touchesLow && ! touchesHigh)
            {
                b.type = FilterType::LowShelf;
                b.freq = freqs[right];
                b.q = 0.7f;
            }
            else if (o.allowShelves && touchesHigh && ! touchesLow)
            {
                b.type = FilterType::HighShelf;
                b.freq = freqs[left];
                b.q = 0.7f;
            }
            else
            {
                b.type = FilterType::Bell;
                const float octaves = juce::jlimit (0.08f, 5.0f, std::log2 (freqs[right] / juce::jmax (1.0f, freqs[left])));
                b.q = (float) juce::jlimit (0.1, 18.0, FilterMath::bandwidthToQ (octaves));
            }

            // least-squares gain refinement against the true band shape
            BandParams unit = b;
            unit.gain = b.gain >= 0 ? 6.0f : -6.0f;
            auto shape = responseDb (unit, freqs);
            double num = 0.0, den = 0.0;
            for (size_t i = iLo; i <= iHi; ++i)
            {
                const double s = shape[i] / unit.gain;   // normalised shape
                num += s * residual[i];
                den += s * s;
            }
            if (den > 1.0e-9)
                b.gain = (float) juce::jlimit (-24.0, 24.0, num / den);

            if (std::abs (b.gain) < 0.25f) { residual[peak] = 0.0f; continue; }

            const auto r = responseDb (b, freqs);
            for (size_t i = 0; i < n; ++i) residual[i] -= r[i];

            result.push_back (b);
        }

        std::sort (result.begin(), result.end(), [] (auto& a, auto& b) { return a.freq < b.freq; });
        return result;
    }
}
