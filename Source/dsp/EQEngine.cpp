#include "EQEngine.h"

namespace uhud
{
    namespace
    {
        inline double tickSVF (const FilterStage& c, double x, double& ic1, double& ic2) noexcept
        {
            const double v3 = x - ic2;
            const double v1 = c.a1 * ic1 + c.a2 * v3;
            const double v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
            ic1 = 2.0 * v1 - ic1;
            ic2 = 2.0 * v2 - ic2;
            return c.m0 * x + c.m1 * v1 + c.m2 * v2;
        }

        inline double tickStage (const FilterStage& c, double x, double& a, double& b) noexcept
        {
            if (c.kind == FilterStage::Kind::SVF)
                return tickSVF (c, x, a, b);

            // TPT one-pole
            const double v = (x - a) * c.G;
            const double lp = v + a;
            a = lp + v;
            if (c.kind == FilterStage::Kind::FracShelf) return x + c.m1 * lp;
            return c.kind == FilterStage::Kind::OnePoleLP ? lp : x - lp;
        }

        inline bool structuralDiffers (const BandParams& a, const BandParams& b) noexcept
        {
            auto order = [] (const BandParams& p) { return (int) std::floor (p.slopeDb / 6.0f + 1.0e-4f); };
            return a.isActive() != b.isActive() || a.type != b.type || order (a) != order (b)
                || a.stereo != b.stereo;
        }

        inline double timeToCoef (double ms, double fs) noexcept
        {
            return 1.0 - std::exp (-1.0 / (juce::jmax (0.01, ms) * 0.001 * fs));
        }

        inline bool flushDenormal (double& v) noexcept
        {
            if (std::abs (v) < 1.0e-20) { v = 0.0; return true; }
            return false;
        }
    }

    void IIREQEngine::BandState::clearState() noexcept
    {
        for (auto& c : s1) std::fill (std::begin (c), std::end (c), 0.0);
        for (auto& c : s2) std::fill (std::begin (c), std::end (c), 0.0);
        d1[0] = d1[1] = d2[0] = d2[1] = 0.0;
        envelope = 0.0;
    }

    void IIREQEngine::prepare (double fs, int maxBlockSize, int)
    {
        sampleRate = fs;
        const double smoothTime = 0.03;
        for (auto& b : bands)
        {
            b.logFreq.reset (fs, smoothTime);
            b.gain.reset (fs, smoothTime);
            b.logQ.reset (fs, smoothTime);
            b.dynRange.reset (fs, smoothTime);
            b.threshold.reset (fs, smoothTime);
            b.initialised = false;
        }
        for (auto& v : soloInput) v.assign ((size_t) juce::jmax (kSubBlock, maxBlockSize), 0.0f);
        reset();
    }

    void IIREQEngine::reset()
    {
        for (auto& b : bands)
        {
            b.clearState();
            b.amount = b.target.isActive() ? 1.0 : 0.0;
            b.dynGainDb.store (0.0f);
        }
        soloS1[0] = soloS1[1] = soloS2[0] = soloS2[1] = 0.0;
    }

    void IIREQEngine::setBandParams (const std::array<BandParams, kNumBands>& params) noexcept
    {
        int newSolo = -1;
        for (int i = 0; i < kNumBands; ++i)
        {
            auto& b = bands[(size_t) i];
            const auto& p = params[(size_t) i];
            b.target = p;

            const double lf = std::log2 (juce::jlimit (5.0, sampleRate * 0.49, (double) p.freq));
            const double lq = std::log2 (juce::jlimit (0.025, 40.0, (double) p.q));

            if (! b.initialised)
            {
                b.current = p;
                b.logFreq.setCurrentAndTargetValue (lf);
                b.gain.setCurrentAndTargetValue (p.gain);
                b.logQ.setCurrentAndTargetValue (lq);
                b.dynRange.setCurrentAndTargetValue (p.dynRange);
                b.threshold.setCurrentAndTargetValue (p.threshold);
                b.amount = p.isActive() ? 1.0 : 0.0;
                b.initialised = true;
                applyStructural (b);
            }
            else
            {
                b.logFreq.setTargetValue (lf);
                b.gain.setTargetValue (p.gain);
                b.logQ.setTargetValue (lq);
                b.dynRange.setTargetValue (p.dynRange);
                b.threshold.setTargetValue (p.threshold);
                if (structuralDiffers (b.current, p))
                    b.pendingStructural = true;
            }

            b.attackCoef  = timeToCoef (p.attackMs, sampleRate);
            b.releaseCoef = timeToCoef (p.releaseMs, sampleRate);

            if (p.used && p.solo && newSolo < 0)
                newSolo = i;
        }

        if (newSolo >= 0)
            soloBand = newSolo;
    }

    void IIREQEngine::applyStructural (BandState& b) noexcept
    {
        b.current.used = b.target.used;
        b.current.bypass = b.target.bypass;
        b.current.type = b.target.type;
        b.current.slopeDb = b.target.slopeDb;
        b.current.stereo = b.target.stereo;
        b.clearState();   // the band is out of circuit (amount == 0) here, so this is click-free
        b.pendingStructural = false;
    }

    void IIREQEngine::processBandChunk (BandState& b, float* const* ch, int numChannels, int start, int n,
                                        double amountStart, double amountEnd,
                                        const float* const* sc, int scChannels) noexcept
    {
        // ---- choose channels / domain ----
        const auto mode = b.current.stereo;
        if (numChannels == 1 && (mode == StereoMode::Right || mode == StereoMode::Side))
            return;

        const bool msMode = numChannels == 2 && (mode == StereoMode::Mid || mode == StereoMode::Side);
        const double fastAtk = timeToCoef (0.5, sampleRate),  fastRel = timeToCoef (15.0, sampleRate);
        const double slowAtk = timeToCoef (15.0, sampleRate), slowRel = timeToCoef (200.0, sampleRate);
        // gain bands move their gain; cut / notch / band-pass bands fade in and out with the signal
        const bool gainType = b.current.typeHasGain();
        const bool isDynamicIIR = b.current.dynamic && ! (b.current.spectral && gainType);
        double dynMix = 1.0;
        const bool contentMode = b.current.content != Content::All;

        float* L = ch[0] + start;
        float* R = numChannels > 1 ? ch[1] + start : nullptr;


        // ---- dynamic detector (on the band's own domain, pre-filter) ----
        double dynOffset = 0.0;
        if (isDynamicIIR || contentMode)
        {
            // detector source: the band's own signal, or the external sidechain
            const bool useSc = b.current.extSidechain && sc != nullptr && scChannels > 0;
            const float* dL = useSc ? sc[0] + start : L;
            const float* dR = useSc ? (scChannels > 1 ? sc[1] + start : nullptr) : R;
            const bool detMs = msMode && dR != nullptr;

            for (int i = 0; i < n; ++i)
            {
                double level = 0.0;
                if (detMs)
                {
                    const double m = 0.5 * ((double) dL[i] + (double) dR[i]);
                    const double s = 0.5 * ((double) dL[i] - (double) dR[i]);
                    const double x = mode == StereoMode::Mid ? m : s;
                    level = std::abs (tickSVF (b.detector, x, b.d1[0], b.d2[0]));
                }
                else
                {
                    const bool useL = mode != StereoMode::Right || dR == nullptr;
                    const bool useR = dR != nullptr && mode != StereoMode::Left;
                    if (useL) level = std::abs (tickSVF (b.detector, dL[i], b.d1[0], b.d2[0]));
                    if (useR) level = juce::jmax (level, std::abs (tickSVF (b.detector, dR[i], b.d1[1], b.d2[1])));
                }

                const double coef = level > b.envelope ? b.attackCoef : b.releaseCoef;
                b.envelope += coef * (level - b.envelope);
                // transient detector: fast vs. slow envelope
                b.fastEnv += (level > b.fastEnv ? fastAtk : fastRel) * (level - b.fastEnv);
                b.slowEnv += (level > b.slowEnv ? slowAtk : slowRel) * (level - b.slowEnv);
            }
            flushDenormal (b.envelope);
            flushDenormal (b.fastEnv);
            flushDenormal (b.slowEnv);

            const float envDb = (float) juce::Decibels::gainToDecibels (b.envelope, -120.0);
            BandParams dp = b.current;
            dp.dynRange = (float) b.dynRange.getCurrentValue();
            dp.threshold = (float) b.threshold.getCurrentValue();
            if (isDynamicIIR)
            {
                if (gainType)
                {
                    dynOffset = dp.dynamicOffsetDb (envDb);
                }
                else
                {
                    if (std::abs (dp.dynRange) < 0.01f) dp.dynRange = -12.0f;
                    dynMix = juce::jlimit (0.0, 1.0, std::abs ((double) dp.dynamicOffsetDb (envDb)) / std::abs ((double) dp.dynRange));
                }
            }
            if (contentMode)
            {
                // transientness 0..1: how far the fast envelope sits above the slow one
                const double fastDb = juce::Decibels::gainToDecibels (b.fastEnv, -120.0);
                const double slowDb = juce::Decibels::gainToDecibels (b.slowEnv, -120.0);
                const double t = juce::jlimit (0.0, 1.0, (fastDb - slowDb - 1.5) / 4.0);
                dynMix *= b.current.content == Content::Transient ? t : 1.0 - t;
            }
        }
        else
        {
            b.envelope = 0.0;
            b.fastEnv = b.slowEnv = 0.0;
        }
        // dynamic engagement of non-gain bands scales the band's cross-fade amount
        {
            const double m0 = b.dynMixPrev;
            b.dynMixPrev = dynMix;
            amountStart *= m0;
            amountEnd *= dynMix;
        }
        b.dynGainDb.store ((float) (gainType ? dynOffset : (dynMix - 1.0) * 12.0), std::memory_order_relaxed);
        const double ampStep = (amountEnd - amountStart) / (double) n;

        // ---- (re)design for this chunk ----
        BandParams p = b.current;
        p.freq = (float) std::exp2 (b.logFreq.getCurrentValue());
        p.q = (float) std::exp2 (b.logQ.getCurrentValue());
        const float g = (float) (b.gain.getCurrentValue() + dynOffset);
        b.design = FilterMath::design (p, g, sampleRate);
        const auto& d = b.design;

        auto runCascade = [&d] (double x, double* s1, double* s2) noexcept
        {
            for (int st = 0; st < d.numStages; ++st)
                x = tickStage (d.stages[st], x, s1[st], s2[st]);
            return x * d.outputScale;
        };

        double amt = amountStart;
        if (msMode)
        {
            for (int i = 0; i < n; ++i, amt += ampStep)
            {
                const double m = 0.5 * ((double) L[i] + (double) R[i]);
                const double s = 0.5 * ((double) L[i] - (double) R[i]);
                double mOut = m, sOut = s;
                if (mode == StereoMode::Mid) { const double y = runCascade (m, b.s1[0], b.s2[0]); mOut = m + amt * (y - m); }
                else                         { const double y = runCascade (s, b.s1[0], b.s2[0]); sOut = s + amt * (y - s); }
                L[i] = (float) (mOut + sOut);
                R[i] = (float) (mOut - sOut);
            }
        }
        else
        {
            const bool doL = mode != StereoMode::Right;
            const bool doR = R != nullptr && (mode == StereoMode::Stereo || mode == StereoMode::Right || mode == StereoMode::Mid);
            double a = amountStart;
            if (doL)
                for (int i = 0; i < n; ++i, a += ampStep)
                {
                    const double x = L[i];
                    L[i] = (float) (x + a * (runCascade (x, b.s1[0], b.s2[0]) - x));
                }
            a = amountStart;
            if (doR)
                for (int i = 0; i < n; ++i, a += ampStep)
                {
                    const double x = R[i];
                    R[i] = (float) (x + a * (runCascade (x, b.s1[1], b.s2[1]) - x));
                }
        }

        for (int c = 0; c < 2; ++c)
            for (int st = 0; st < d.numStages; ++st)
            {
                flushDenormal (b.s1[c][st]);
                flushDenormal (b.s2[c][st]);
            }
    }

    void IIREQEngine::process (float* const* ch, int numChannels, int numSamples,
                               const float* const* sc, int scChannels) noexcept
    {
        numChannels = juce::jlimit (1, 2, numChannels);
        const double fadeStep = 1.0 / (0.012 * sampleRate);   // 12 ms structural cross-fade

        bool anySolo = false;
        for (auto& b : bands)
            anySolo = anySolo || (b.target.used && b.target.solo);

        for (int start = 0; start < numSamples; start += kSubBlock)
        {
            const int n = juce::jmin (kSubBlock, numSamples - start);

            // keep a copy of the input for solo
            if (anySolo || soloAmount > 0.0)
            {
                // a soloed band keyed by the sidechain lets you listen to its key signal
                const bool soloSc = soloBand >= 0 && bands[(size_t) soloBand].target.extSidechain
                                    && bands[(size_t) soloBand].target.dynamic && sc != nullptr && scChannels > 0;
                for (int c = 0; c < numChannels; ++c)
                {
                    const float* src = soloSc ? sc[juce::jmin (c, scChannels - 1)] : ch[c];
                    std::copy (src + start, src + start + n, soloInput[c].begin());
                }
            }

            for (auto& b : bands)
            {
                b.logFreq.skip (n);  b.gain.skip (n);  b.logQ.skip (n);
                b.dynRange.skip (n); b.threshold.skip (n);
                b.current.freq = b.target.freq;   b.current.gain = b.target.gain;  b.current.q = b.target.q;
                b.current.dynamic = b.target.dynamic;  b.current.dynRange = b.target.dynRange;
                b.current.threshold = b.target.threshold;  b.current.spectral = b.target.spectral;
                b.current.solo = b.target.solo;
                b.current.extSidechain = b.target.extSidechain;
                b.current.ratio = b.target.ratio;
                b.current.dynBelow = b.target.dynBelow;
                b.current.constantQ = b.target.constantQ;
                if (std::floor (b.current.slopeDb / 6.0f + 1.0e-4f) == std::floor (b.target.slopeDb / 6.0f + 1.0e-4f))
                    b.current.slopeDb = b.target.slopeDb;   // fractional part glides; whole orders cross-fade (structural)
                b.current.content = b.target.content;

                const bool wantOn = b.target.isActive() && ! b.pendingStructural;
                const double targetAmount = wantOn ? 1.0 : 0.0;
                const double a0 = b.amount;
                double a1 = a0;
                if (a0 < targetAmount) a1 = juce::jmin (targetAmount, a0 + fadeStep * n);
                else if (a0 > targetAmount) a1 = juce::jmax (targetAmount, a0 - fadeStep * n);
                b.amount = a1;

                if (a0 <= 0.0 && a1 <= 0.0)
                {
                    if (b.pendingStructural) applyStructural (b);
                    b.dynGainDb.store (0.0f, std::memory_order_relaxed);
                    continue;
                }

                // detector follows band frequency / Q
                {
                    const double f = std::exp2 (b.logFreq.getCurrentValue());
                    const double q = juce::jlimit (0.3, 20.0, std::exp2 (b.logQ.getCurrentValue()));
                    const double g = std::tan (juce::MathConstants<double>::pi * juce::jlimit (10.0, sampleRate * 0.49, f) / sampleRate);
                    b.detector.kind = FilterStage::Kind::SVF;
                    b.detector.g = g; b.detector.k = 1.0 / q;
                    b.detector.m0 = 0.0; b.detector.m1 = 1.0 / q; b.detector.m2 = 0.0;
                    b.detector.finalise();
                }

                processBandChunk (b, ch, numChannels, start, n, a0, a1, sc, scChannels);
            }

            // ---- solo: replace output by the band-passed input around the soloed band ----
            const double soloTarget = anySolo ? 1.0 : 0.0;
            const double s0 = soloAmount;
            double s1 = s0;
            if (s0 < soloTarget) s1 = juce::jmin (soloTarget, s0 + fadeStep * n);
            else if (s0 > soloTarget) s1 = juce::jmax (soloTarget, s0 - fadeStep * n);
            soloAmount = s1;

            if ((s0 > 0.0 || s1 > 0.0) && soloBand >= 0)
            {
                const auto& sb = bands[(size_t) soloBand];
                const double f = std::exp2 (sb.logFreq.getCurrentValue());
                double q = std::exp2 (sb.logQ.getCurrentValue());
                if (! sb.target.typeHasGain() && sb.target.type != FilterType::BandPass && sb.target.type != FilterType::Notch)
                    q = 0.7;
                q = juce::jlimit (0.2, 30.0, q);
                soloFilter.kind = FilterStage::Kind::SVF;
                soloFilter.g = std::tan (juce::MathConstants<double>::pi * juce::jlimit (10.0, sampleRate * 0.49, f) / sampleRate);
                soloFilter.k = 1.0 / q;
                soloFilter.m0 = 0.0; soloFilter.m1 = 1.0 / q; soloFilter.m2 = 0.0;
                soloFilter.finalise();

                const double step = (s1 - s0) / n;
                for (int c = 0; c < numChannels; ++c)
                {
                    double a = s0;
                    for (int i = 0; i < n; ++i, a += step)
                    {
                        const double y = tickSVF (soloFilter, soloInput[c][(size_t) i], soloS1[c], soloS2[c]);
                        auto& out = ch[c][start + i];
                        out = (float) (out + a * (y - out));
                    }
                    flushDenormal (soloS1[c]); flushDenormal (soloS2[c]);
                }
            }
        }
    }
}
