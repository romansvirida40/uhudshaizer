#include "Parameters.h"

namespace uhud
{
    const juce::Array<float>& slopePresetsDb()
    {
        static const juce::Array<float> s { 6.0f, 12.0f, 18.0f, 24.0f, 36.0f, 48.0f, 72.0f, 96.0f };
        return s;
    }

    float migrateSlopeValue (float stored, bool oldFormat)
    {
        // 1.0 / 1.1 stored the slope as a choice index 0..7
        if (oldFormat)
            return slopePresetsDb()[juce::jlimit (0, 7, juce::roundToInt (stored))];
        return juce::jlimit (kMinSlopeDb, kMaxSlopeDb, stored);
    }

    const juce::StringArray& contentNames()
    {
        static const juce::StringArray s { "All", "Transient", "Sustain" };
        return s;
    }

    const juce::StringArray& filterTypeNames()
    {
        // index order is fixed (FilterType); names follow the usual "cut" wording:
        // Low Pass removes the highs (High Cut), High Pass removes the lows (Low Cut).
        static const juce::StringArray s { "Bell", "Low Shelf", "High Shelf", "High Cut (Low Pass)", "Low Cut (High Pass)",
                                           "Notch", "Band Pass", "Tilt Shelf", "All Pass" };
        return s;
    }

    const juce::StringArray& stereoModeNames()
    {
        static const juce::StringArray s { "Stereo", "Left", "Right", "Mid", "Side" };
        return s;
    }

    const juce::StringArray& processingModeNames()
    {
        static const juce::StringArray s { "Zero Latency", "Natural Phase", "Linear Phase" };
        return s;
    }

    const juce::StringArray& characterNames()
    {
        static const juce::StringArray s { "Clean", "Subtle", "Warm", "Tube", "Tape" };
        return s;
    }

    const juce::StringArray& rageLevelNames()
    {
        static const juce::StringArray s = []
        {
            juce::StringArray a;
            a.add (juce::String (juce::CharPointer_UTF8 ("\xd0\xa1\xd0\x9b\xd0\x90\xd0\x91\xd0\x9e")));                                  // СЛАБО
            a.add (juce::String (juce::CharPointer_UTF8 ("\xd0\xa1\xd0\xa0\xd0\x95\xd0\x94\xd0\x9d\xd0\x95")));                          // СРЕДНЕ
            a.add (juce::String (juce::CharPointer_UTF8 ("\xd0\xa1\xd0\x9e \xd0\x92\xd0\xa1\xd0\x95\xd0\x99 \xd0\xa1\xd0\x98\xd0\x9b\xd0\xab")));  // СО ВСЕЙ СИЛЫ
            return a;
        }();
        return s;
    }

    const juce::StringArray& oversamplingNames()
    {
        static const juce::StringArray s { "1x", "2x", "4x", "8x" };
        return s;
    }

    const juce::StringArray& bellShapeNames()
    {
        static const juce::StringArray s { "Proportional Q", "Constant Q" };
        return s;
    }

    const juce::StringArray& linearPhaseLengthNames()
    {
        static const juce::StringArray s { "Low (2048)", "Medium (8192)", "High (16384)" };
        return s;
    }

    juce::String ID::band (int bandIndex, const char* suffix)
    {
        return "b" + juce::String (bandIndex + 1) + "_" + suffix;
    }

    float defaultBandFrequency (int bandIndex)
    {
        // spread log-evenly 30 Hz .. 16 kHz
        const auto t = (float) bandIndex / (float) (kNumBands - 1);
        return 30.0f * std::pow (16000.0f / 30.0f, t);
    }

    static juce::NormalisableRange<float> logRange (float minV, float maxV, float centre)
    {
        juce::NormalisableRange<float> r (minV, maxV);
        r.setSkewForCentre (centre);
        return r;
    }

    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
    {
        using namespace juce;
        AudioProcessorValueTreeState::ParameterLayout layout;

        auto hzToText = [] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz"
                                                                 : String (v, v < 100.0f ? 1 : 0) + " Hz"; };
        auto textToHz = [] (const String& t)
        {
            auto s = t.trim().toLowerCase();
            auto v = s.getFloatValue();
            if (s.containsChar ('k')) v *= 1000.0f;
            return v;
        };
        auto dbToText = [] (float v, int) { return String (v, 1) + " dB"; };
        auto msToText = [] (float v, int) { return v < 10.0f ? String (v, 2) + " ms" : String (v, 0) + " ms"; };

        for (int b = 0; b < kNumBands; ++b)
        {
            auto group = std::make_unique<AudioProcessorParameterGroup> ("band" + String (b + 1),
                                                                         "Band " + String (b + 1), " | ");
            const auto prefix = "Band " + String (b + 1) + " ";
            auto pid = [b] (const char* s) { return ParameterID { ID::band (b, s), 1 }; };

            group->addChild (std::make_unique<AudioParameterBool> (pid (ID::used), prefix + "Used", false));
            group->addChild (std::make_unique<AudioParameterChoice> (pid (ID::type), prefix + "Type", filterTypeNames(), 0));
            group->addChild (std::make_unique<AudioParameterFloat> (pid (ID::freq), prefix + "Frequency",
                logRange (10.0f, 30000.0f, 1000.0f), defaultBandFrequency (b),
                AudioParameterFloatAttributes().withLabel ("Hz").withStringFromValueFunction (hzToText).withValueFromStringFunction (textToHz)));
            group->addChild (std::make_unique<AudioParameterFloat> (pid (ID::gain), prefix + "Gain",
                NormalisableRange<float> (-30.0f, 30.0f, 0.01f), 0.0f,
                AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction (dbToText)));
            group->addChild (std::make_unique<AudioParameterFloat> (pid (ID::q), prefix + "Q",
                logRange (0.025f, 40.0f, 1.0f), 1.0f,
                AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 2); })));
            group->addChild (std::make_unique<AudioParameterFloat> (pid (ID::slope), prefix + "Slope",
                logRange (kMinSlopeDb, kMaxSlopeDb, 24.0f), 12.0f,
                AudioParameterFloatAttributes().withLabel ("dB/oct")
                    .withStringFromValueFunction ([] (float v, int) { return String (v, std::abs (v - std::round (v)) < 0.05f ? 0 : 1) + " dB/oct"; })
                    .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue(); })));
            group->addChild (std::make_unique<AudioParameterChoice> (pid (ID::stereo), prefix + "Stereo Mode", stereoModeNames(), 0));
            group->addChild (std::make_unique<AudioParameterBool> (pid (ID::dynOn), prefix + "Dynamic", false));
            group->addChild (std::make_unique<AudioParameterFloat> (pid (ID::dynRange), prefix + "Dynamic Range",
                NormalisableRange<float> (-30.0f, 30.0f, 0.01f), 0.0f,
                AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction (dbToText)));
            group->addChild (std::make_unique<AudioParameterFloat> (pid (ID::threshold), prefix + "Threshold",
                NormalisableRange<float> (-80.0f, 0.0f, 0.01f), -30.0f,
                AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction (dbToText)));
            group->addChild (std::make_unique<AudioParameterFloat> (pid (ID::attack), prefix + "Attack",
                logRange (0.1f, 500.0f, 15.0f), 10.0f,
                AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction (msToText)));
            group->addChild (std::make_unique<AudioParameterFloat> (pid (ID::release), prefix + "Release",
                logRange (5.0f, 5000.0f, 150.0f), 120.0f,
                AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction (msToText)));
            group->addChild (std::make_unique<AudioParameterBool> (pid (ID::spectral), prefix + "Spectral", false));
            group->addChild (std::make_unique<AudioParameterBool> (pid (ID::sidechain), prefix + "External Sidechain", false));
            group->addChild (std::make_unique<AudioParameterFloat> (pid (ID::ratio), prefix + "Ratio",
                logRange (1.0f, 20.0f, 4.0f), 4.0f,
                AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + ":1"; })));
            group->addChild (std::make_unique<AudioParameterBool> (pid (ID::dynBelow), prefix + "Trigger Below", false));
            group->addChild (std::make_unique<AudioParameterChoice> (pid (ID::content), prefix + "Content", contentNames(), 0));
            group->addChild (std::make_unique<AudioParameterBool> (pid (ID::solo), prefix + "Solo", false));
            group->addChild (std::make_unique<AudioParameterBool> (pid (ID::bypass), prefix + "Bypass", false));

            layout.add (std::move (group));
        }

        auto global = std::make_unique<AudioProcessorParameterGroup> ("global", "Global", " | ");
        global->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ID::outputGain, 1 }, "Output Gain",
            NormalisableRange<float> (-36.0f, 36.0f, 0.01f), 0.0f,
            AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction (dbToText)));
        global->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ID::outputPan, 1 }, "Output Pan",
            NormalisableRange<float> (-1.0f, 1.0f, 0.001f), 0.0f,
            AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
            {
                if (std::abs (v) < 0.005f) return String ("C");
                return String (std::round (std::abs (v) * 100.0f)) + (v < 0 ? "L" : "R");
            })));
        global->addChild (std::make_unique<AudioParameterBool> (ParameterID { ID::phaseInvert, 1 }, "Phase Invert", false));
        global->addChild (std::make_unique<AudioParameterBool> (ParameterID { ID::autoGain, 1 }, "Auto Gain", false));
        global->addChild (std::make_unique<AudioParameterBool> (ParameterID { ID::globalBypass, 1 }, "Bypass", false));
        global->addChild (std::make_unique<AudioParameterChoice> (ParameterID { ID::procMode, 1 }, "Processing Mode", processingModeNames(), 0));
        global->addChild (std::make_unique<AudioParameterChoice> (ParameterID { ID::lpLength, 1 }, "Linear Phase Quality", linearPhaseLengthNames(), 1));
        global->addChild (std::make_unique<AudioParameterChoice> (ParameterID { ID::character, 1 }, "Character", characterNames(), 0));
        global->addChild (std::make_unique<AudioParameterChoice> (ParameterID { ID::oversampling, 1 }, "Oversampling", oversamplingNames(), 2));
        global->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ID::mix, 1 }, "Mix",
            NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
            AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction ([] (float v, int) { return String (v, 0) + " %"; })));
        global->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ID::width, 1 }, "Stereo Width",
            NormalisableRange<float> (0.0f, 200.0f, 0.1f), 100.0f,
            AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction ([] (float v, int) { return String (v, 0) + " %"; })));
        global->addChild (std::make_unique<AudioParameterBool> (ParameterID { ID::delta, 1 }, "Delta", false));
        global->addChild (std::make_unique<AudioParameterChoice> (ParameterID { ID::bellShape, 1 }, "Bell Shape", bellShapeNames(), 0));
        layout.add (std::move (global));

        auto rage = std::make_unique<AudioProcessorParameterGroup> ("rage", "Rage Mode", " | ");
        rage->addChild (std::make_unique<AudioParameterBool> (ParameterID { ID::rageOn, 1 }, "Rage Mode", false));
        rage->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ID::rageAmount, 1 }, "Rage Amount",
            NormalisableRange<float> (0.0f, 100.0f, 0.1f), 20.0f,
            AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction ([] (float v, int) { return String (v, 0) + " %"; })));
        rage->addChild (std::make_unique<AudioParameterBool> (ParameterID { ID::rageRandom, 1 }, "Rage Random", false));
        rage->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ID::rageMix, 1 }, "Rage Mix",
            NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
            AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction ([] (float v, int) { return String (v, 0) + " %"; })));
        rage->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ID::rageOutput, 1 }, "Rage Output",
            NormalisableRange<float> (-24.0f, 12.0f, 0.01f), 0.0f,
            AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction (dbToText)));
        layout.add (std::move (rage));

        return layout;
    }

    void BandParamPointers::attach (juce::AudioProcessorValueTreeState& s, int b)
    {
        auto get = [&] (const char* suffix)
        {
            auto* p = s.getRawParameterValue (ID::band (b, suffix));
            jassert (p != nullptr);
            return p;
        };
        used = get (ID::used);       type = get (ID::type);      freq = get (ID::freq);
        gain = get (ID::gain);       q = get (ID::q);            slope = get (ID::slope);
        stereo = get (ID::stereo);   dyn = get (ID::dynOn);      range = get (ID::dynRange);
        thresh = get (ID::threshold); attack = get (ID::attack); release = get (ID::release);
        spectral = get (ID::spectral); solo = get (ID::solo);    bypass = get (ID::bypass);
        sidechain = get (ID::sidechain);
        ratio = get (ID::ratio);         below = get (ID::dynBelow);      content = get (ID::content);
    }

    BandParams BandParamPointers::read() const noexcept
    {
        BandParams p;
        p.used = used->load() > 0.5f;
        p.type = (FilterType) juce::jlimit (0, kNumFilterTypes - 1, (int) type->load());
        p.freq = freq->load();
        p.gain = gain->load();
        p.q = q->load();
        p.slopeDb = juce::jlimit (kMinSlopeDb, kMaxSlopeDb, slope->load());
        p.content = (Content) juce::jlimit (0, 2, (int) content->load());
        p.stereo = (StereoMode) juce::jlimit (0, 4, (int) stereo->load());
        p.dynamic = dyn->load() > 0.5f;
        p.dynRange = range->load();
        p.threshold = thresh->load();
        p.attackMs = attack->load();
        p.releaseMs = release->load();
        p.spectral = spectral->load() > 0.5f;
        p.solo = solo->load() > 0.5f;
        p.bypass = bypass->load() > 0.5f;
        p.extSidechain = sidechain->load() > 0.5f;
        p.ratio = ratio->load();
        p.dynBelow = below->load() > 0.5f;
        return p;
    }
}
