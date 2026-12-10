#include "FilterMath.h"

namespace uhud
{
    std::complex<double> FilterStage::responseAt (std::complex<double> s) const noexcept
    {
        switch (kind)
        {
            case Kind::OnePoleLP: return 1.0 / (1.0 + s);
            case Kind::OnePoleHP: return s / (1.0 + s);
            case Kind::FracShelf: return (s + (1.0 + m1)) / (s + 1.0);
            case Kind::SVF:
            default:
            {
                const auto den = s * s + k * s + 1.0;
                return (m0 * den + m1 * s + m2) / den;
            }
        }
    }

    namespace FilterMath
    {
        static double prewarp (double freq, double sampleRate)
        {
            const auto f = juce::jlimit (1.0, sampleRate * 0.4995, freq);
            return std::tan (juce::MathConstants<double>::pi * f / sampleRate);
        }

        static FilterStage svf (double g, double k, double m0, double m1, double m2, double analogFc)
        {
            FilterStage s;
            s.analogFc = analogFc;
            s.kind = FilterStage::Kind::SVF;
            s.g = g; s.k = k; s.m0 = m0; s.m1 = m1; s.m2 = m2;
            s.finalise();
            return s;
        }

        static void addButterworth (BandDesign& d, bool highPass, int order, double g, double userQ, double fc)
        {
            // Butterworth pole Qs, with the user Q scaling the most resonant stage.
            const double resonance = userQ / 0.70710678;
            const int numSvf = order / 2;

            if (order % 2 == 1)
            {
                FilterStage s;
                s.kind = highPass ? FilterStage::Kind::OnePoleHP : FilterStage::Kind::OnePoleLP;
                s.g = g; s.analogFc = fc; s.finalise();
                d.addStage (s);
            }

            for (int i = 0; i < numSvf; ++i)
            {
                double theta;
                if (order % 2 == 0) theta = juce::MathConstants<double>::pi * (2.0 * i + 1.0) / (2.0 * order);
                else                theta = juce::MathConstants<double>::pi * (i + 1.0) / order;

                double q = 1.0 / (2.0 * std::cos (theta));
                if (i == numSvf - 1) q *= resonance;   // most resonant stage (largest theta)
                q = juce::jlimit (0.05, 60.0, q);
                const double k = 1.0 / q;

                if (highPass) d.addStage (svf (g, k, 1.0, -k, -1.0, fc));
                else          d.addStage (svf (g, k, 0.0, 0.0, 1.0, fc));
            }
        }

        // Fractional part of a slope: Oustaloup approximation of (s / (s+1))^alpha (high pass) or
        // (1 / (1+s))^alpha (low pass) with first-order shelves spread over three decades.
        static void addFractional (BandDesign& d, bool highPass, double alpha, double fc, double fs)
        {
            const int N = kFracSections;
            double wb, wh;
            if (highPass) { wb = 1.0e-3; wh = 1.0; }
            else          { wb = 1.0; wh = juce::jmin (1000.0, 0.45 * fs / fc); }
            const bool usable = alpha > 1.0e-4 && wh > wb * 1.5;
            for (int k = 1; k <= N; ++k)
            {
                double z = 1.0, p = 1.0;
                if (usable)
                {
                    const double ratio = wh / wb;
                    z = wb * std::pow (ratio, (2.0 * k - 1.0 - alpha) / (2.0 * N));
                    p = wb * std::pow (ratio, (2.0 * k - 1.0 + alpha) / (2.0 * N));
                    if (! highPass) std::swap (z, p);   // reciprocal for the low pass
                }
                FilterStage st;
                st.kind = FilterStage::Kind::FracShelf;
                st.analogFc = p * fc;
                st.g = prewarp (p * fc, fs);
                st.m1 = z / p - 1.0;                     // (s + z/p) / (s + 1) in the stage's own units
                st.finalise();
                d.addStage (st);
            }
            if (usable && ! highPass)
                d.outputScale *= std::pow (wb / wh, alpha);   // the cascade's LF gain is (wh/wb)^a: bring it back to 1
        }

        BandDesign design (const BandParams& p, float gainDb, double sampleRate)
        {
            BandDesign d;
            const double q = juce::jlimit (0.025, 40.0, (double) p.q);
            const double k = 1.0 / q;
            const double g = prewarp (p.freq, sampleRate);
            const double fc = juce::jmax (1.0, (double) p.freq);
            const double orderF = juce::jlimit (1.0, (double) kMaxOrder, (double) p.slopeDb / 6.0);
            const int order = juce::jlimit (1, kMaxOrder, (int) std::floor (orderF + 1.0e-4));
            const double alpha = order >= kMaxOrder ? 0.0 : juce::jmax (0.0, orderF - order);
            const int cascades = juce::jmax (1, juce::roundToInt (orderF / 2.0));

            switch (p.type)
            {
                case FilterType::Bell:
                {
                    const double A = std::pow (10.0, gainDb / 40.0);
                    // Proportional Q: poles narrow as the gain grows (classic digital bell).
                    // Constant Q: the bandwidth stays the same at every gain (boost/cut mirror images).
                    const double kb = p.constantQ ? (A >= 1.0 ? 1.0 / q : 1.0 / (q * A * A))
                                                  : 1.0 / (q * A);
                    d.addStage (svf (g, kb, 1.0, kb * (A * A - 1.0), 0.0, fc));
                    break;
                }
                case FilterType::LowShelf:
                {
                    const double A = std::pow (10.0, gainDb / 40.0);
                    const double gs = g / std::sqrt (A);
                    d.addStage (svf (gs, k, 1.0, k * (A - 1.0), A * A - 1.0, fc / std::sqrt (A)));
                    break;
                }
                case FilterType::HighShelf:
                {
                    const double A = std::pow (10.0, gainDb / 40.0);
                    const double gs = g * std::sqrt (A);
                    d.addStage (svf (gs, k, A * A, k * (1.0 - A) * A, 1.0 - A * A, fc * std::sqrt (A)));
                    break;
                }
                case FilterType::TiltShelf:
                {
                    // High shelf with the full gain, then half of it removed overall:
                    // lows go -gain/2, highs go +gain/2, pivot at the band frequency.
                    const double A = std::pow (10.0, gainDb / 40.0);
                    const double gs = g * std::sqrt (A);
                    const double kt = juce::jmin (k, 1.41421356);   // keep tilt gentle
                    d.addStage (svf (gs, kt, A * A, kt * (1.0 - A) * A, 1.0 - A * A, fc * std::sqrt (A)));
                    d.outputScale = std::pow (10.0, -gainDb / 40.0);
                    break;
                }
                case FilterType::LowPass:  addButterworth (d, false, order, g, q, fc); addFractional (d, false, alpha, fc, sampleRate); break;
                case FilterType::HighPass: addButterworth (d, true,  order, g, q, fc); addFractional (d, true,  alpha, fc, sampleRate); break;
                case FilterType::Notch:
                    for (int i = 0; i < cascades; ++i) d.addStage (svf (g, k, 1.0, -k, 0.0, fc));
                    break;
                case FilterType::BandPass:
                    for (int i = 0; i < cascades; ++i) d.addStage (svf (g, k, 0.0, k, 0.0, fc));
                    break;
                case FilterType::AllPass:
                    d.addStage (svf (g, k, 1.0, -2.0 * k, 0.0, fc));
                    break;
            }
            return d;
        }

        double magnitude (const BandDesign& d, double f, double sampleRate, bool analog)
        {
            std::complex<double> h (d.outputScale, 0.0);
            const double fClamped = juce::jlimit (1.0, sampleRate * 0.49999, f);
            const double warped = analog ? 0.0 : std::tan (juce::MathConstants<double>::pi * fClamped / sampleRate);
            // Note: the analog prototype is used by Linear Phase mode (no cramping near Nyquist).

            for (int i = 0; i < d.numStages; ++i)
            {
                const auto& st = d.stages[i];
                // In the analog case we need the stage's "true" cutoff: g was prewarped as tan(pi fc/fs),
                // so fc = atan(g) * fs / pi; the analog prototype is evaluated at f / fc.
                const double w = analog ? f / st.analogFc : warped / st.g;
                h *= st.responseAt ({ 0.0, w });
            }
            return std::abs (h);
        }

        double bandMagnitudeDb (const BandParams& p, float gainDb, double f, double sampleRate, bool analog)
        {
            const auto d = design (p, gainDb, sampleRate);
            return juce::Decibels::gainToDecibels (magnitude (d, f, sampleRate, analog), -200.0);
        }

        double bellDb (double freq, double gainDb, double q, double f)
        {
            BandParams p;
            p.type = FilterType::Bell;
            p.freq = (float) freq;
            p.q = (float) q;
            return bandMagnitudeDb (p, (float) gainDb, f, 192000.0, true);
        }
    }

    void CurveCalculator::build (const std::array<BandParams, kNumBands>& params, double sampleRate, bool analog,
                                 const float* dynamicGainDb)
    {
        fs = sampleRate;
        analogResponse = analog;
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto& p = params[(size_t) b];
            active[(size_t) b] = p.isActive();
            if (! p.used) continue;
            const float g = p.gain + (dynamicGainDb != nullptr ? dynamicGainDb[b] : 0.0f);
            designs[(size_t) b] = FilterMath::design (p, g, fs);
        }
    }

    double CurveCalculator::bandDb (int band, double f) const
    {
        return juce::Decibels::gainToDecibels (FilterMath::magnitude (designs[(size_t) band], f, fs, analogResponse), -200.0);
    }

    double CurveCalculator::totalDb (double f) const
    {
        double sum = 0.0;
        for (int b = 0; b < kNumBands; ++b)
            if (active[(size_t) b])
                sum += bandDb (b, f);
        return sum;
    }
}
