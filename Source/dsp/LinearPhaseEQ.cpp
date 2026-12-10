#include "LinearPhaseEQ.h"

namespace uhud
{
    namespace
    {
        uint64_t hashParams (const std::array<BandParams, kNumBands>& p, int length, double fs)
        {
            uint64_t h = 1469598103934665603ull;
            auto mix = [&h] (const void* data, size_t n)
            {
                auto* b = static_cast<const uint8_t*> (data);
                for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; }
            };
            for (auto& b : p)
            {
                const bool active = b.isActive();
                mix (&active, sizeof (active));
                if (! active) continue;
                mix (&b.type, sizeof (b.type)); mix (&b.freq, sizeof (b.freq)); mix (&b.gain, sizeof (b.gain));
                mix (&b.q, sizeof (b.q)); mix (&b.slopeDb, sizeof (b.slopeDb)); mix (&b.content, sizeof (b.content)); mix (&b.stereo, sizeof (b.stereo));
                mix (&b.solo, sizeof (b.solo)); mix (&b.constantQ, sizeof (b.constantQ));
            }
            mix (&length, sizeof (length));
            mix (&fs, sizeof (fs));
            return h;
        }
    }

    LinearPhaseEQ::LinearPhaseEQ() : juce::Thread ("Uhudshaizer LinearPhase")
    {
        for (auto& s : sets)
            for (auto& v : s.spectra)
                v.assign ((size_t) kMaxPartitions * kBins, Cpx {});

        for (int c = 0; c < 2; ++c)
        {
            inBlock[c].assign (kBlock, 0.0f);
            prevBlock[c].assign (kBlock, 0.0f);
            outBlock[c].assign (kBlock, 0.0f);
            tmpOut[c].assign (kFftSize * 2, 0.0f);
            fdl[c].assign ((size_t) kMaxPartitions * kBins, Cpx {});
            accum[c].assign (kBins, Cpx {});
            accumOld[c].assign (kBins, Cpx {});
        }
        fftBuffer.assign (kFftSize * 2, 0.0f);
        startThread (juce::Thread::Priority::low);
    }

    LinearPhaseEQ::~LinearPhaseEQ()
    {
        stopThread (2000);
    }

    void LinearPhaseEQ::prepare (double fs)
    {
        sampleRate = fs;
        {
            const juce::SpinLock::ScopedLockType sl (requestLock);
            lastRequestHash = 0;   // force a redesign at the new rate
        }
        reset();
    }

    void LinearPhaseEQ::reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            std::fill (inBlock[c].begin(), inBlock[c].end(), 0.0f);
            std::fill (prevBlock[c].begin(), prevBlock[c].end(), 0.0f);
            std::fill (outBlock[c].begin(), outBlock[c].end(), 0.0f);
            std::fill (fdl[c].begin(), fdl[c].end(), Cpx {});
        }
        fdlPos = 0;
        ioPos = 0;
    }

    void LinearPhaseEQ::requestDesign (const std::array<BandParams, kNumBands>& params, int lengthTaps)
    {
        const auto h = hashParams (params, lengthTaps, sampleRate);
        {
            const juce::SpinLock::ScopedLockType sl (requestLock);
            if (h == lastRequestHash)
                return;
            lastRequestHash = h;
            requestedParams = params;
            requestedLength = juce::jlimit (1024, kMaxLength, lengthTaps);
            hasRequest = true;
        }
        notify();
    }

    void LinearPhaseEQ::run()
    {
        std::array<BandParams, kNumBands> params;
        while (! threadShouldExit())
        {
            int length = 0;
            {
                const juce::SpinLock::ScopedLockType sl (requestLock);
                if (hasRequest)
                {
                    params = requestedParams;
                    length = requestedLength;
                    hasRequest = false;
                }
            }

            if (length == 0)
            {
                wait (200);
                continue;
            }

            // find a free slot (not active, fading or already waiting)
            int slot = -1;
            for (int attempt = 0; attempt < 500 && slot < 0 && ! threadShouldExit(); ++attempt)
            {
                const int a = activeSet.load(), f = fadingSet.load();
                int r = readySet.load();
                for (int i = 0; i < 3; ++i)
                    if (i != a && i != f && i != r) { slot = i; break; }

                if (slot < 0)
                {
                    // a design is already queued and unconsumed: replace it if the audio thread is idle
                    int expected = r;
                    if (r >= 0 && readySet.compare_exchange_strong (expected, -1))
                        slot = r;
                    else
                        wait (5);
                }
            }
            if (slot < 0)
                continue;

            designInto (sets[slot], params, length);
            readySet.store (slot);

            // with no audio running yet, activate immediately so isReady() becomes true
            if (activeSet.load() < 0)
            {
                int expected = slot;
                if (readySet.compare_exchange_strong (expected, -1))
                {
                    activeSet.store (slot);
                    latencySamples.store (sets[slot].length / 2 + kBlock);
                }
            }
        }
    }

    void LinearPhaseEQ::designInto (FilterSet& set, const std::array<BandParams, kNumBands>& params, int N)
    {
        const double fs = sampleRate;
        const int half = N / 2;

        // ---- zero-phase target responses on N/2+1 bins ----
        std::vector<double> HL ((size_t) half + 1, 1.0), HR = HL, HM = HL, HS = HL;

        int soloBand = -1;
        for (int b = 0; b < kNumBands; ++b)
            if (params[(size_t) b].used && params[(size_t) b].solo) { soloBand = b; break; }

        for (int b = 0; b < kNumBands; ++b)
        {
            const auto& p = params[(size_t) b];
            // Transient / Sustain bands are applied by the minimum-phase dynamic stage after the FIR
            if (! p.isActive() || soloBand >= 0 || p.content != Content::All) continue;
            const auto d = FilterMath::design (p, p.gain, fs);

            for (int k = 0; k <= half; ++k)
            {
                const double f = juce::jmax (1.0, (double) k * fs / (double) N);
                const double m = FilterMath::magnitude (d, f, fs, true);
                switch (p.stereo)
                {
                    case StereoMode::Stereo: HL[(size_t) k] *= m; HR[(size_t) k] *= m; break;
                    case StereoMode::Left:   HL[(size_t) k] *= m; break;
                    case StereoMode::Right:  HR[(size_t) k] *= m; break;
                    case StereoMode::Mid:    HM[(size_t) k] *= m; break;
                    case StereoMode::Side:   HS[(size_t) k] *= m; break;
                }
            }
        }

        if (soloBand >= 0)
        {
            BandParams bp = params[(size_t) soloBand];
            if (! bp.typeHasGain() && bp.type != FilterType::BandPass && bp.type != FilterType::Notch) bp.q = 0.7f;
            bp.type = FilterType::BandPass;
            bp.slopeDb = 12.0f;
            const auto d = FilterMath::design (bp, 0.0f, fs);
            for (int k = 0; k <= half; ++k)
            {
                const double f = juce::jmax (1.0, (double) k * fs / (double) N);
                HL[(size_t) k] = HR[(size_t) k] = FilterMath::magnitude (d, f, fs, true);
            }
        }

        bool cross = false;
        for (int k = 0; k <= half && ! cross; ++k)
            cross = std::abs (HM[(size_t) k] - HS[(size_t) k]) > 1.0e-6;

        // ---- spectra -> windowed symmetric impulse responses -> partitioned spectra ----
        const int order = juce::roundToInt (std::log2 ((double) N));
        juce::dsp::FFT bigFft (order);
        std::vector<float> work ((size_t) N * 2);
        std::vector<float> window ((size_t) N);
        juce::dsp::WindowingFunction<float>::fillWindowingTables (window.data(), (size_t) N,
                                                                 juce::dsp::WindowingFunction<float>::kaiser, false, 7.0f);
        std::vector<float> ir ((size_t) N);
        std::vector<float> part ((size_t) kFftSize * 2);

        set.length = N;
        set.numPartitions = (N + kBlock - 1) / kBlock;
        set.crossTerms = cross;

        for (int filt = 0; filt < 4; ++filt)
        {
            if (! cross && (filt == 1 || filt == 2))
            {
                std::fill (set.spectra[filt].begin(), set.spectra[filt].end(), Cpx {});
                continue;
            }

            std::fill (work.begin(), work.end(), 0.0f);
            for (int k = 0; k <= half; ++k)
            {
                const double mid = 0.5 * (HM[(size_t) k] + HS[(size_t) k]);
                const double dif = 0.5 * (HM[(size_t) k] - HS[(size_t) k]);
                double v = 0.0;
                switch (filt)
                {
                    case 0: v = mid * HL[(size_t) k]; break;
                    case 1: v = dif * HR[(size_t) k]; break;
                    case 2: v = dif * HL[(size_t) k]; break;
                    default: v = mid * HR[(size_t) k]; break;
                }
                work[(size_t) k * 2] = (float) v;   // real, zero phase
                work[(size_t) k * 2 + 1] = 0.0f;
            }
            bigFft.performRealOnlyInverseTransform (work.data());

            // rotate (centre at N/2) + window
            for (int n = 0; n < N; ++n)
                ir[(size_t) n] = work[(size_t) ((n + half) % N)] * window[(size_t) n];

            for (int p = 0; p < set.numPartitions; ++p)
            {
                std::fill (part.begin(), part.end(), 0.0f);
                for (int n = 0; n < kBlock; ++n)
                {
                    const int idx = p * kBlock + n;
                    if (idx < N) part[(size_t) n] = ir[(size_t) idx];
                }
                fft.performRealOnlyForwardTransform (part.data(), true);
                auto* dst = set.spectra[filt].data() + (size_t) p * kBins;
                for (int k = 0; k < kBins; ++k)
                    dst[k] = Cpx (part[(size_t) k * 2], part[(size_t) k * 2 + 1]);
            }
        }
    }

    void LinearPhaseEQ::processBlock (int, int numChannels) noexcept
    {
        // 1. input spectra into the frequency-domain delay line
        fdlPos = (fdlPos + kMaxPartitions - 1) % kMaxPartitions;
        for (int c = 0; c < numChannels; ++c)
        {
            std::copy (prevBlock[c].begin(), prevBlock[c].end(), fftBuffer.begin());
            std::copy (inBlock[c].begin(), inBlock[c].end(), fftBuffer.begin() + kBlock);
            std::fill (fftBuffer.begin() + kFftSize, fftBuffer.end(), 0.0f);
            fft.performRealOnlyForwardTransform (fftBuffer.data(), true);
            auto* dst = fdl[c].data() + (size_t) fdlPos * kBins;
            for (int k = 0; k < kBins; ++k)
                dst[k] = Cpx (fftBuffer[(size_t) k * 2], fftBuffer[(size_t) k * 2 + 1]);
            std::copy (inBlock[c].begin(), inBlock[c].end(), prevBlock[c].begin());
        }

        // 2. accept a newly designed filter set
        if (fadingSet.load() < 0 && ! hardSwitch)
        {
            const int r = readySet.load();
            if (r >= 0)
            {
                int expected = r;
                if (readySet.compare_exchange_strong (expected, -1))
                {
                    const int a = activeSet.load();
                    if (a >= 0 && sets[a].length != sets[r].length)
                    {
                        hardSwitch = true;   // different latency: fade out, switch, fade in
                        hardStage = 0;
                        fadingSet.store (r); // remember pending set here
                    }
                    else
                    {
                        fadingSet.store (a);
                        activeSet.store (r);
                        latencySamples.store (sets[r].length / 2 + kBlock);
                        fadePos = 0;
                    }
                }
            }
        }

        auto convolve = [this, numChannels] (const FilterSet& s, std::vector<Cpx>* out)
        {
            for (int c = 0; c < 2; ++c) std::fill (out[c].begin(), out[c].end(), Cpx {});
            const bool stereo = numChannels > 1;
            for (int p = 0; p < s.numPartitions; ++p)
            {
                const int slot = (fdlPos + p) % kMaxPartitions;
                const Cpx* xL = fdl[0].data() + (size_t) slot * kBins;
                const Cpx* xR = fdl[stereo ? 1 : 0].data() + (size_t) slot * kBins;
                const Cpx* hA = s.spectra[0].data() + (size_t) p * kBins;
                const Cpx* hB = s.spectra[1].data() + (size_t) p * kBins;
                const Cpx* hC = s.spectra[2].data() + (size_t) p * kBins;
                const Cpx* hD = s.spectra[3].data() + (size_t) p * kBins;

                if (! stereo)
                {
                    for (int k = 0; k < kBins; ++k) out[0][(size_t) k] += xL[k] * hA[k];
                    continue;
                }
                for (int k = 0; k < kBins; ++k)
                {
                    out[0][(size_t) k] += xL[k] * hA[k];
                    out[1][(size_t) k] += xR[k] * hD[k];
                }
                if (s.crossTerms)
                    for (int k = 0; k < kBins; ++k)
                    {
                        out[0][(size_t) k] += xR[k] * hB[k];
                        out[1][(size_t) k] += xL[k] * hC[k];
                    }
            }
        };

        auto toTime = [this] (const std::vector<Cpx>& spec, float* dest)
        {
            for (int k = 0; k < kBins; ++k)
            {
                fftBuffer[(size_t) k * 2] = spec[(size_t) k].real();
                fftBuffer[(size_t) k * 2 + 1] = spec[(size_t) k].imag();
            }
            fft.performRealOnlyInverseTransform (fftBuffer.data());
            std::copy (fftBuffer.begin() + kBlock, fftBuffer.begin() + kFftSize, dest);   // overlap-save
        };

        const int a = activeSet.load();
        if (a < 0)
        {
            for (int c = 0; c < numChannels; ++c)
                std::fill (outBlock[c].begin(), outBlock[c].end(), 0.0f);
            return;
        }

        convolve (sets[a], accum);
        for (int c = 0; c < numChannels; ++c)
            toTime (accum[c], outBlock[c].data());

        if (hardSwitch)
        {
            // stage 0: fade out on old set; stage 1: switch + fade in on new set
            const bool fadingIn = hardStage == 1;
            for (int c = 0; c < numChannels; ++c)
                for (int n = 0; n < kBlock; ++n)
                {
                    const float t = (float) n / (float) kBlock;
                    outBlock[c][(size_t) n] *= fadingIn ? t : 1.0f - t;
                }
            if (hardStage == 0)
            {
                const int pending = fadingSet.load();
                activeSet.store (pending);
                fadingSet.store (-1);
                latencySamples.store (sets[pending].length / 2 + kBlock);
                hardStage = 1;
            }
            else
            {
                hardSwitch = false;
            }
            return;
        }

        const int f = fadingSet.load();
        if (f >= 0)
        {
            convolve (sets[f], accumOld);
            for (int c = 0; c < numChannels; ++c)
            {
                toTime (accumOld[c], tmpOut[c].data());
                for (int n = 0; n < kBlock; ++n)
                {
                    const float t = ((float) fadePos * kBlock + (float) n) / (float) (kFadeBlocks * kBlock);
                    outBlock[c][(size_t) n] = outBlock[c][(size_t) n] * t + tmpOut[c][(size_t) n] * (1.0f - t);
                }
            }
            if (++fadePos >= kFadeBlocks)
                fadingSet.store (-1);
        }
    }

    void LinearPhaseEQ::process (float* const* ch, int numChannels, int numSamples) noexcept
    {
        numChannels = juce::jlimit (1, 2, numChannels);
        for (int i = 0; i < numSamples; ++i)
        {
            for (int c = 0; c < numChannels; ++c)
            {
                const float x = ch[c][i];
                ch[c][i] = outBlock[c][(size_t) ioPos];
                inBlock[c][(size_t) ioPos] = x;
            }
            if (++ioPos == kBlock)
            {
                ioPos = 0;
                processBlock (0, numChannels);
            }
        }
    }
}
