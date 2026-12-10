#include "Detect.h"
#include "Assist.h"
#include "CurveFitter.h"

namespace uhud::Detect
{
    namespace
    {
        struct Profile
        {
            float slopeLo, slopeHi;             // dB/oct below / above 1 kHz (power density)
            float lowRollHz, lowRollDb;         // extra roll-off below
            float highRollHz, highRollDb;       // extra roll-off above
            float bumpHz, bumpOct, bumpDb;      // optional presence bump
            float minHz, maxHz;                 // range that is judged
            float rumbleHz;                     // below this, energy is "rumble"
        };

        // Mix / master, vocal, bass, drums, instrument
        const Profile profiles[] {
            { 3.0f, 4.5f,  35.0f,  6.0f, 14000.0f, 6.0f,    0.0f, 1.0f, 0.0f,  30.0f, 16000.0f, 24.0f },
            { 1.0f, 4.5f, 110.0f, 12.0f, 12000.0f, 6.0f, 3000.0f, 1.0f, 2.0f, 100.0f, 14000.0f, 75.0f },
            { 2.0f, 7.0f,  35.0f, 12.0f,  4000.0f, 6.0f,    0.0f, 1.0f, 0.0f,  35.0f,  5000.0f, 26.0f },
            { 3.0f, 3.5f,  40.0f,  8.0f, 14000.0f, 6.0f,    0.0f, 1.0f, 0.0f,  35.0f, 16000.0f, 28.0f },
            { 2.0f, 4.5f,  90.0f, 10.0f, 12000.0f, 6.0f,    0.0f, 1.0f, 0.0f,  80.0f, 14000.0f, 55.0f },
        };
        constexpr int kNumProfiles = (int) (sizeof (profiles) / sizeof (profiles[0]));

        const Profile& profile (int i) { return profiles[juce::jlimit (0, kNumProfiles - 1, i)]; }

        std::vector<float> displayFreqs()
        {
            std::vector<float> f ((size_t) Analyzer::kDisplayPoints);
            for (int i = 0; i < Analyzer::kDisplayPoints; ++i) f[(size_t) i] = Analyzer::pointToFrequency (i);
            return f;
        }

        juce::String u (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

        struct Names { const char* excess; const char* excessHint; const char* deficit; const char* deficitHint; float upTo; };
        const Names names[] {
            { "\xd0\x93\xd1\x83\xd0\xbb / \xd0\xbb\xd0\xb8\xd1\x88\xd0\xbd\xd0\xb8\xd0\xb9 \xd1\x81\xd0\xb0\xd0\xb1",    "\xd0\x9d\xd0\xb8\xd0\xb7 \xd0\xb3\xd1\x83\xd0\xb4\xd0\xb8\xd1\x82 \xd0\xb8 \xd1\x81\xd1\x8a\xd0\xb5\xd0\xb4\xd0\xb0\xd0\xb5\xd1\x82 \xd0\xb7\xd0\xb0\xd0\xbf\xd0\xb0\xd1\x81 \xd0\xb3\xd1\x80\xd0\xbe\xd0\xbc\xd0\xba\xd0\xbe\xd1\x81\xd1\x82\xd0\xb8", "\xd0\x9d\xd0\xb5 \xd1\x85\xd0\xb2\xd0\xb0\xd1\x82\xd0\xb0\xd0\xb5\xd1\x82 \xd1\x81\xd0\xb0\xd0\xb1\xd0\xb0",      "\xd0\x9d\xd0\xb5\xd1\x82 \xd0\xb3\xd0\xbb\xd1\x83\xd0\xb1\xd0\xb8\xd0\xbd\xd1\x8b \xd1\x81\xd0\xbd\xd0\xb8\xd0\xb7\xd1\x83",                 60.0f },
            { "\xd0\x91\xd1\x83\xd0\xb1\xd0\xbd\xd1\x8f\xd1\x89\xd0\xb8\xd0\xb9 \xd0\xb1\xd0\xb0\xd1\x81",        "\xd0\x91\xd0\xb0\xd1\x81 \xd0\xb1\xd1\x83\xd0\xb1\xd0\xbd\xd0\xb8\xd1\x82 \xd0\xb8 \xd0\xb7\xd0\xb0\xd0\xba\xd1\x80\xd1\x8b\xd0\xb2\xd0\xb0\xd0\xb5\xd1\x82 \xd0\xbe\xd1\x81\xd1\x82\xd0\xb0\xd0\xbb\xd1\x8c\xd0\xbd\xd0\xbe\xd0\xb5",    "\xd0\x9d\xd0\xb5 \xd1\x85\xd0\xb2\xd0\xb0\xd1\x82\xd0\xb0\xd0\xb5\xd1\x82 \xd0\xb1\xd0\xb0\xd1\x81\xd0\xb0",      "\xd0\x97\xd0\xb2\xd1\x83\xd0\xba \xd1\x82\xd0\xbe\xd0\xbd\xd0\xba\xd0\xb8\xd0\xb9, \xd0\xb1\xd0\xb5\xd0\xb7 \xd0\xb2\xd0\xb5\xd1\x81\xd0\xb0",            150.0f },
            { "\xd0\x9c\xd1\x83\xd1\x82\xd1\x8c",                "\xd0\x97\xd0\xb2\xd1\x83\xd0\xba \xd0\xb3\xd1\x80\xd1\x8f\xd0\xb7\xd0\xbd\xd1\x8b\xd0\xb9 \xd0\xb8 \xd0\xb2\xd0\xb0\xd1\x82\xd0\xbd\xd1\x8b\xd0\xb9",               "\xd0\x9d\xd0\xb5 \xd1\x85\xd0\xb2\xd0\xb0\xd1\x82\xd0\xb0\xd0\xb5\xd1\x82 \xd1\x82\xd0\xb5\xd0\xbb\xd0\xb0",      "\xd0\x97\xd0\xb2\xd1\x83\xd0\xba \xd1\x85\xd1\x83\xd0\xb4\xd0\xbe\xd0\xb9 \xd0\xb8 \xd1\x85\xd0\xbe\xd0\xbb\xd0\xbe\xd0\xb4\xd0\xbd\xd1\x8b\xd0\xb9",            400.0f },
            { "\xd0\x9a\xd0\xbe\xd1\x80\xd0\xbe\xd0\xb1\xd0\xbe\xd1\x87\xd0\xbd\xd1\x8b\xd0\xb9 \xd0\xb7\xd0\xb2\xd1\x83\xd0\xba",     "\xd0\x97\xd0\xb2\xd1\x83\xd1\x87\xd0\xb8\xd1\x82 \xd0\xba\xd0\xb0\xd0\xba \xd0\xb8\xd0\xb7 \xd0\xba\xd0\xb0\xd1\x80\xd1\x82\xd0\xbe\xd0\xbd\xd0\xbd\xd0\xbe\xd0\xb9 \xd0\xba\xd0\xbe\xd1\x80\xd0\xbe\xd0\xb1\xd0\xba\xd0\xb8",     "\xd0\x9d\xd0\xb5 \xd1\x85\xd0\xb2\xd0\xb0\xd1\x82\xd0\xb0\xd0\xb5\xd1\x82 \xd1\x81\xd0\xb5\xd1\x80\xd0\xb5\xd0\xb4\xd0\xb8\xd0\xbd\xd1\x8b",  "\xd0\xa1\xd0\xb5\xd1\x80\xd0\xb5\xd0\xb4\xd0\xb8\xd0\xbd\xd0\xb0 \xd0\xbf\xd1\x80\xd0\xbe\xd0\xb2\xd0\xb0\xd0\xbb\xd0\xb5\xd0\xbd\xd0\xb0, \xd0\xb7\xd0\xb2\xd1\x83\xd0\xba \xd0\xbf\xd1\x83\xd1\x81\xd1\x82\xd0\xbe\xd0\xb9", 1000.0f },
            { "\xd0\x93\xd0\xbd\xd1\x83\xd1\x81\xd0\xb0\xd0\xb2\xd0\xbe\xd1\x81\xd1\x82\xd1\x8c",          "\xd0\x97\xd0\xb2\xd1\x83\xd0\xba \xd0\xb2 \xd0\xbd\xd0\xbe\xd1\x81, \xd0\xba\xd0\xb0\xd0\xba \xd0\xb8\xd0\xb7 \xd1\x82\xd0\xb5\xd0\xbb\xd0\xb5\xd1\x84\xd0\xbe\xd0\xbd\xd0\xb0",         "\xd0\x9d\xd0\xb5 \xd1\x85\xd0\xb2\xd0\xb0\xd1\x82\xd0\xb0\xd0\xb5\xd1\x82 \xd1\x87\xd0\xb8\xd1\x82\xd0\xb0\xd0\xb5\xd0\xbc\xd0\xbe\xd1\x81\xd1\x82\xd0\xb8", "\xd0\x9f\xd0\xbb\xd0\xbe\xd1\x85\xd0\xbe \xd1\x81\xd0\xbb\xd1\x8b\xd1\x88\xd0\xbd\xd0\xbe \xd0\xb2 \xd0\xbc\xd0\xb8\xd0\xba\xd1\x81\xd0\xb5",           2500.0f },
            { "\xd0\xa0\xd0\xb5\xd0\xb7\xd0\xba\xd0\xbe\xd1\x81\xd1\x82\xd1\x8c",            "\xd0\xa0\xd0\xb5\xd0\xb6\xd0\xb5\xd1\x82 \xd1\x83\xd1\x88\xd0\xb8 \xd0\xbd\xd0\xb0 \xd0\xb3\xd1\x80\xd0\xbe\xd0\xbc\xd0\xba\xd0\xbe\xd1\x81\xd1\x82\xd0\xb8",              "\xd0\x9d\xd0\xb5 \xd1\x85\xd0\xb2\xd0\xb0\xd1\x82\xd0\xb0\xd0\xb5\xd1\x82 \xd0\xbf\xd1\x80\xd0\xb8\xd1\x81\xd1\x83\xd1\x82\xd1\x81\xd1\x82\xd0\xb2\xd0\xb8\xd1\x8f", "\xd0\x97\xd0\xb2\xd1\x83\xd0\xba \xd0\xb4\xd0\xb0\xd0\xbb\xd0\xb5\xd0\xba\xd0\xbe, \xd0\xbd\xd0\xb5\xd1\x82 \xd1\x87\xd1\x91\xd1\x82\xd0\xba\xd0\xbe\xd1\x81\xd1\x82\xd0\xb8",     5500.0f },
            { "\xd0\xa8\xd0\xb8\xd0\xbf\xd0\xb5\xd0\xbd\xd0\xb8\xd0\xb5 / \xd1\x81\xd0\xb8\xd0\xb1\xd0\xb8\xd0\xbb\xd1\x8f\xd0\xbd\xd1\x82\xd1\x8b", "\xd0\xa1\xd0\xb2\xd0\xb8\xd1\x81\xd1\x82\xd1\x8f\xd1\x89\xd0\xb8\xd0\xb5 \xc2\xab\xd1\x81\xc2\xbb \xd0\xb8 \xc2\xab\xd1\x88\xc2\xbb",                 "\xd0\x9d\xd0\xb5 \xd1\x85\xd0\xb2\xd0\xb0\xd1\x82\xd0\xb0\xd0\xb5\xd1\x82 \xd1\x8f\xd1\x80\xd0\xba\xd0\xbe\xd1\x81\xd1\x82\xd0\xb8",   "\xd0\xa2\xd1\x83\xd1\x81\xd0\xba\xd0\xbb\xd0\xbe \xd0\xb8 \xd0\xb3\xd0\xbb\xd1\x83\xd1\x85\xd0\xbe",                 10000.0f },
            { "\xd0\x9a\xd0\xbe\xd0\xbb\xd1\x8e\xd1\x87\xd0\xb8\xd0\xb9 \xd0\xb2\xd0\xb5\xd1\x80\xd1\x85",        "\xd0\x92\xd0\xb5\xd1\x80\xd1\x85 \xd1\x81\xd0\xbb\xd0\xb8\xd1\x88\xd0\xba\xd0\xbe\xd0\xbc \xd1\x8f\xd1\x80\xd0\xba\xd0\xb8\xd0\xb9 \xd0\xb8 \xd0\xba\xd0\xbe\xd0\xbb\xd1\x8e\xd1\x87\xd0\xb8\xd0\xb9",        "\xd0\x9d\xd0\xb5 \xd1\x85\xd0\xb2\xd0\xb0\xd1\x82\xd0\xb0\xd0\xb5\xd1\x82 \xd0\xb2\xd0\xbe\xd0\xb7\xd0\xb4\xd1\x83\xd1\x85\xd0\xb0",   "\xd0\x9d\xd0\xb5\xd1\x82 \xd0\xb1\xd0\xbb\xd0\xb5\xd1\x81\xd0\xba\xd0\xb0 \xd0\xb8 \xd0\xbf\xd1\x80\xd0\xbe\xd1\x81\xd1\x82\xd0\xbe\xd1\x80\xd0\xb0 \xd1\x81\xd0\xb2\xd0\xb5\xd1\x80\xd1\x85\xd1\x83",   1.0e9f },
        };

        void nameFor (Suggestion& s)
        {
            if (s.kind == Kind::Rumble)
            {
                s.name = u ("\xd0\x93\xd1\x83\xd0\xbb \xd0\xbd\xd0\xb8\xd0\xb6\xd0\xb5 ") + juce::String (juce::roundToInt (s.band.freq)) + u (" \xd0\x93\xd1\x86");
                s.hint = u ("\xd0\x9d\xd0\xb5\xd1\x81\xd0\xbb\xd1\x8b\xd1\x88\xd0\xbd\xd1\x8b\xd0\xb9 \xd0\xbd\xd0\xb8\xd0\xb7, \xd0\xba\xd0\xbe\xd1\x82\xd0\xbe\xd1\x80\xd1\x8b\xd0\xb9 \xd1\x82\xd1\x80\xd0\xb0\xd1\x82\xd0\xb8\xd1\x82 \xd0\xb7\xd0\xb0\xd0\xbf\xd0\xb0\xd1\x81 \xd0\xb3\xd1\x80\xd0\xbe\xd0\xbc\xd0\xba\xd0\xbe\xd1\x81\xd1\x82\xd0\xb8");
                return;
            }
            if (s.kind == Kind::Resonance)
            {
                s.name = u ("\xd0\xa0\xd0\xb5\xd0\xb7\xd0\xbe\xd0\xbd\xd0\xb0\xd0\xbd\xd1\x81");
                s.hint = u ("\xd0\xa3\xd0\xb7\xd0\xba\xd0\xb8\xd0\xb9 \xd0\xbf\xd0\xb8\xd0\xba, \xd0\xba\xd0\xbe\xd1\x82\xd0\xbe\xd1\x80\xd1\x8b\xd0\xb9 \xd0\xb7\xd0\xb2\xd0\xb5\xd0\xbd\xd0\xb8\xd1\x82");
                return;
            }
            for (auto& n : names)
                if (s.freq < n.upTo)
                {
                    const bool ex = s.kind == Kind::Excess;
                    s.name = u (ex ? n.excess : n.deficit);
                    s.hint = u (ex ? n.excessHint : n.deficitHint);
                    return;
                }
        }

        float median (std::vector<float> v)
        {
            if (v.empty()) return 0.0f;
            std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end());
            return v[v.size() / 2];
        }

        struct Prepared
        {
            std::vector<float> freqs, predicted, smooth, target, dev, eqDb;
            std::vector<bool> valid, contentOk;
            float offset = 0.0f, maxHz = 16000.0f;
            bool ok = false;
        };

        Prepared prepare (const std::vector<float>& inputDb, const std::array<BandParams, kNumBands>& current, const Options& o)
        {
            Prepared p;
            const int N = Analyzer::kDisplayPoints;
            if ((int) inputDb.size() != N) return p;
            if (*std::max_element (inputDb.begin(), inputDb.end()) < -120.0f) return p;

            const auto& prof = profile (o.source);
            p.freqs = displayFreqs();
            p.maxHz = juce::jmin (prof.maxHz, (float) (0.45 * o.sampleRate));

            CurveCalculator calc;
            calc.build (current, o.sampleRate, false);
            p.predicted.resize ((size_t) N);
            p.eqDb.resize ((size_t) N);
            for (int i = 0; i < N; ++i)
            {
                const double f = p.freqs[(size_t) i];
                const double eq = f < 0.49 * o.sampleRate ? juce::jlimit (-60.0, 30.0, calc.totalDb (f)) : 0.0;
                p.eqDb[(size_t) i] = (float) eq;
                p.predicted[(size_t) i] = juce::jmax (-140.0f, inputDb[(size_t) i] + (float) eq);
            }
            p.smooth = CurveFitter::smoothOctave (p.freqs, p.predicted, 1.0f / 3.0f);
            p.target = targetCurve (o.source);

            float maxLevel = -200.0f;
            for (int i = 0; i < N; ++i)
                if (p.freqs[(size_t) i] >= 20.0f && p.freqs[(size_t) i] <= p.maxHz) maxLevel = juce::jmax (maxLevel, p.smooth[(size_t) i]);

            std::vector<float> raw ((size_t) N), ref;
            for (int i = 0; i < N; ++i)
            {
                raw[(size_t) i] = p.smooth[(size_t) i] - p.target[(size_t) i];
                const float f = p.freqs[(size_t) i];
                if (f >= juce::jmax (prof.minHz, 100.0f) && f <= juce::jmin (p.maxHz, 8000.0f)) ref.push_back (raw[(size_t) i]);
            }
            p.offset = median (ref);
            for (auto& v : raw) v -= p.offset;
            p.dev = CurveFitter::smoothOctave (p.freqs, raw, 1.0f / 2.0f);

            p.valid.resize ((size_t) N);
            p.contentOk.resize ((size_t) N);
            for (int i = 0; i < N; ++i)
            {
                const float f = p.freqs[(size_t) i];
                const bool hasSignal = p.smooth[(size_t) i] > maxLevel - 70.0f;
                p.valid[(size_t) i] = f >= prof.minHz && f <= p.maxHz && hasSignal;
                // far below the target = this sound simply has nothing there; boosting would only lift noise
                p.contentOk[(size_t) i] = p.dev[(size_t) i] > -20.0f;
            }
            p.ok = true;
            return p;
        }

        float bellQ (float bwOct)
        {
            const float r = std::exp2 (juce::jlimit (0.25f, 4.0f, bwOct));
            return juce::jlimit (0.4f, 4.0f, std::sqrt (r) / (r - 1.0f));
        }
    }

    const juce::StringArray& sourceNames()
    {
        static const juce::StringArray s { u ("\xd0\x9c\xd0\xb8\xd0\xba\xd1\x81 / \xd0\xbc\xd0\xb0\xd1\x81\xd1\x82\xd0\xb5\xd1\x80"), u ("\xd0\x92\xd0\xbe\xd0\xba\xd0\xb0\xd0\xbb"), u ("\xd0\x91\xd0\xb0\xd1\x81"), u ("\xd0\x91\xd0\xb0\xd1\x80\xd0\xb0\xd0\xb1\xd0\xb0\xd0\xbd\xd1\x8b"), u ("\xd0\x98\xd0\xbd\xd1\x81\xd1\x82\xd1\x80\xd1\x83\xd0\xbc\xd0\xb5\xd0\xbd\xd1\x82") };
        return s;
    }

    std::vector<float> targetCurve (int source)
    {
        const auto& p = profile (source);
        const auto freqs = displayFreqs();
        std::vector<float> c (freqs.size());
        for (size_t i = 0; i < freqs.size(); ++i)
        {
            const float f = freqs[i];
            const float oct = std::log2 (f / 1000.0f);
            float v = oct < 0.0f ? -p.slopeLo * oct : -p.slopeHi * oct;
            if (f < p.lowRollHz)  v -= p.lowRollDb * std::log2 (p.lowRollHz / f);
            if (f > p.highRollHz) v -= p.highRollDb * std::log2 (f / p.highRollHz);
            if (p.bumpDb != 0.0f)
            {
                const float d = std::log2 (f / p.bumpHz) / p.bumpOct;
                v += p.bumpDb * std::exp (-d * d);
            }
            c[i] = v;
        }
        return c;
    }

    std::vector<float> deviation (const std::vector<float>& inputDb, const std::array<BandParams, kNumBands>& current, const Options& o)
    {
        auto p = prepare (inputDb, current, o);
        return p.ok ? p.dev : std::vector<float>();
    }

    std::vector<Suggestion> analyse (const std::vector<float>& inputDb, const std::array<BandParams, kNumBands>& current, const Options& o)
    {
        std::vector<Suggestion> out;
        const auto p = prepare (inputDb, current, o);
        if (! p.ok) return out;

        const auto& prof = profile (o.source);
        const int N = Analyzer::kDisplayPoints;
        const float T = juce::jmax (1.0f, o.thresholdDb);
        const float amount = juce::jlimit (0.0f, 1.0f, o.amount);
        std::vector<std::pair<float, Suggestion>> scored;

        // ---- rumble: energy under the range of this kind of sound ----
        {
            double sum = 0.0;
            int count = 0;
            float level = -200.0f;
            for (int i = 0; i < N; ++i)
            {
                const float f = p.freqs[(size_t) i];
                if (f < 18.0f || f > prof.rumbleHz) continue;
                sum += p.smooth[(size_t) i] - p.target[(size_t) i] - p.offset;
                level = juce::jmax (level, p.smooth[(size_t) i]);
                ++count;
            }
            const float mean = count > 0 ? (float) (sum / count) : 0.0f;
            if (count > 0 && mean > T + 1.0f && level > -110.0f)
            {
                Suggestion s;
                s.kind = Kind::Rumble;
                s.freq = prof.rumbleHz * 0.7f;
                s.loHz = 18.0f;
                s.hiHz = prof.rumbleHz;
                s.deviationDb = mean;
                s.band.used = true;
                s.band.type = FilterType::HighPass;
                s.band.freq = prof.rumbleHz;
                s.band.q = 0.7071f;
                s.band.slopeDb = 24.0f;
                nameFor (s);
                scored.push_back ({ 100.0f + mean, s });      // cheap and almost always right: first
            }
        }

        // ---- broad excess / deficit regions ----
        std::vector<std::pair<int, int>> taken;   // index extents already explained
        auto isTaken = [&] (int i)
        {
            for (auto& t : taken) if (i >= t.first && i <= t.second) return true;
            return false;
        };

        for (const float sign : { 1.0f, -1.0f })
        {
            auto usable = [&] (int i)
            {
                return p.valid[(size_t) i] && (sign > 0.0f || p.contentOk[(size_t) i]);
            };
            std::vector<int> peaks;
            for (int i = 0; i < N; ++i)
            {
                if (! usable (i)) continue;
                const float v = sign * p.dev[(size_t) i];
                if (v <= T) continue;
                bool isMax = true;
                for (int j = juce::jmax (0, i - 4); j <= juce::jmin (N - 1, i + 4) && isMax; ++j)
                    if (j != i && usable (j) && sign * p.dev[(size_t) j] > v) isMax = false;
                if (isMax) peaks.push_back (i);
            }
            std::sort (peaks.begin(), peaks.end(), [&] (int a, int b) { return sign * p.dev[(size_t) a] > sign * p.dev[(size_t) b]; });

            for (const int pk : peaks)
            {
                if (isTaken (pk)) continue;
                const float peakDev = sign * p.dev[(size_t) pk];

                int lo = pk, hi = pk;
                while (lo > 0 && usable (lo - 1) && sign * p.dev[(size_t) lo - 1] > T * 0.5f) --lo;
                while (hi < N - 1 && usable (hi + 1) && sign * p.dev[(size_t) hi + 1] > T * 0.5f) ++hi;
                int hl = pk, hh = pk;
                while (hl > lo && sign * p.dev[(size_t) hl - 1] > peakDev * 0.5f) --hl;
                while (hh < hi && sign * p.dev[(size_t) hh + 1] > peakDev * 0.5f) ++hh;

                double meanSum = 0.0, wSum = 0.0, logF = 0.0;
                for (int i = lo; i <= hi; ++i) meanSum += sign * p.dev[(size_t) i];
                for (int i = hl; i <= hh; ++i)
                {
                    const double w = juce::jmax (0.0f, sign * p.dev[(size_t) i]);
                    wSum += w;
                    logF += w * std::log (p.freqs[(size_t) i]);
                }
                const float mean = (float) (meanSum / (hi - lo + 1));
                const float centre = wSum > 0.0 ? (float) std::exp (logF / wSum) : p.freqs[(size_t) pk];
                const float bwAll = std::log2 (p.freqs[(size_t) hi] / p.freqs[(size_t) lo]);
                const float bwHalf = std::log2 (p.freqs[(size_t) hh] / p.freqs[(size_t) hl]);
                const bool touchesLow  = p.freqs[(size_t) lo] <= prof.minHz * 1.15f || lo == 0 || ! usable (lo - 1);
                const bool touchesHigh = p.freqs[(size_t) hi] >= p.maxHz / 1.15f || hi == N - 1 || ! usable (hi + 1);

                Suggestion s;
                s.kind = sign > 0.0f ? Kind::Excess : Kind::Deficit;
                s.deviationDb = sign * peakDev;
                s.loHz = p.freqs[(size_t) lo];
                s.hiHz = p.freqs[(size_t) hi];
                s.band.used = true;
                const float cap = sign > 0.0f ? 9.0f : 6.0f;
                float mag;

                if (touchesLow && bwAll > 1.0f && p.freqs[(size_t) pk] < 250.0f && p.freqs[(size_t) lo] < 80.0f)
                {
                    s.band.type = FilterType::LowShelf;
                    s.band.freq = juce::jlimit (30.0f, 300.0f, p.freqs[(size_t) hi] / 1.5f);
                    s.band.q = 0.7071f;
                    s.freq = std::sqrt (s.loHz * s.hiHz);
                    mag = mean;
                }
                else if (touchesHigh && bwAll > 1.0f && p.freqs[(size_t) pk] > 3000.0f)
                {
                    s.band.type = FilterType::HighShelf;
                    s.band.freq = juce::jlimit (2000.0f, 16000.0f, p.freqs[(size_t) lo] * 1.5f);
                    s.band.q = 0.7071f;
                    s.freq = std::sqrt (s.loHz * s.hiHz);
                    mag = mean;
                }
                else
                {
                    s.band.type = FilterType::Bell;
                    s.band.freq = centre;
                    s.band.q = bellQ (bwHalf);
                    s.freq = centre;
                    mag = peakDev;
                }
                s.band.gain = -sign * juce::jmin (cap, mag * amount);
                if (std::abs (s.band.gain) < 1.0f) { taken.push_back ({ lo, hi }); continue; }

                // already handled: a band of the same direction sits on this problem (the user's own or an
                // applied suggestion). What is left over is the user's call, so don't nag about it again.
                bool handled = false;
                for (auto& b : current)
                {
                    if (! b.used || b.bypass || b.gain * s.band.gain <= 0.0f || std::abs (b.gain) < 1.0f) continue;
                    const bool sameShelf = b.type == s.band.type && s.band.type != FilterType::Bell
                                           && std::abs (std::log2 (b.freq / s.band.freq)) < 1.0f;
                    const bool bellNear = (b.type == FilterType::Bell || s.band.type == FilterType::Bell)
                                          && b.freq >= s.loHz / 1.2f && b.freq <= s.hiHz * 1.2f
                                          && std::abs (std::log2 (b.freq / s.band.freq)) < 0.6f;
                    handled = handled || sameShelf || bellNear;
                }
                // the opposite of what the EQ already does there on purpose (a low cut, a deliberate dip or boost):
                // that is the user's choice, not a problem to fix
                {
                    float eqHere = 0.0f;
                    for (int i = hl; i <= hh; ++i) eqHere += p.eqDb[(size_t) i];
                    eqHere /= (float) (hh - hl + 1);
                    if (eqHere * s.band.gain < 0.0f && std::abs (eqHere) >= 3.0f) handled = true;
                }
                if (handled) { taken.push_back ({ lo, hi }); continue; }
                nameFor (s);
                taken.push_back ({ lo, hi });
                scored.push_back ({ mag * std::sqrt (juce::jmax (0.33f, bwAll)), s });
            }
        }

        // ---- narrow resonances that ring through the whole take ----
        {
            const auto res = Assist::findResonances (p.predicted, 3, 6.0f);
            for (auto& r : res)
            {
                if (r.freq < prof.minHz || r.freq > p.maxHz) continue;
                bool near = false;
                for (auto& b : current)
                    near = near || (b.used && ! b.bypass && std::abs (std::log2 (r.freq / b.freq)) < 1.0f / 6.0f);
                for (auto& sc : scored)
                    near = near || (sc.second.kind == Kind::Excess && sc.second.band.type == FilterType::Bell
                                    && std::abs (std::log2 (r.freq / sc.second.band.freq)) < 0.25f);
                if (near) continue;

                Suggestion s;
                s.kind = Kind::Resonance;
                s.freq = r.freq;
                s.loHz = r.freq / std::exp2 (1.0f / 12.0f);
                s.hiHz = r.freq * std::exp2 (1.0f / 12.0f);
                s.deviationDb = r.excessDb;
                s.band = Assist::fixForResonance (r);
                s.band.dynRange = -juce::jlimit (2.0f, 12.0f, r.excessDb * amount * 1.2f);
                s.band.threshold = juce::jlimit (-90.0f, -12.0f, r.levelDb - 15.0f);
                nameFor (s);
                scored.push_back ({ r.excessDb * 0.6f, s });
            }
        }

        std::sort (scored.begin(), scored.end(), [] (auto& a, auto& b) { return a.first > b.first; });
        for (auto& sc : scored)
        {
            if ((int) out.size() >= o.maxSuggestions) break;
            out.push_back (sc.second);
        }
        std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.freq < b.freq; });
        return out;
    }
}
