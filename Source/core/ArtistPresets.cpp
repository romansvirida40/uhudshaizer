#include "ArtistPresets.h"
#include "../PluginProcessor.h"

namespace uhud::Artists
{
    namespace
    {
        juce::String u (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

        BandParams band (FilterType type, float freq, float gain, float q, float slope = 12.0f)
        {
            BandParams b;
            b.used = true;
            b.type = type;
            b.freq = freq;
            b.gain = gain;
            b.q = q;
            b.slopeDb = slope;
            return b;
        }

        BandParams cut (float freq, float slope)        { return band (FilterType::HighPass, freq, 0.0f, 0.7071f, slope); }
        BandParams highCut (float freq, float slope)    { return band (FilterType::LowPass, freq, 0.0f, 0.7071f, slope); }
        BandParams bell (float freq, float gain, float q) { return band (FilterType::Bell, freq, gain, q); }
        BandParams lowShelf (float freq, float gain)    { return band (FilterType::LowShelf, freq, gain, 0.7071f); }
        BandParams highShelf (float freq, float gain)   { return band (FilterType::HighShelf, freq, gain, 0.7071f); }

        // de-esser style dynamic cut: acts only on loud moments
        BandParams deEss (float freq, float q, float range, float threshold, float attack = 1.0f, float release = 60.0f)
        {
            auto b = bell (freq, 0.0f, q);
            b.dynamic = true;
            b.dynRange = range;
            b.threshold = threshold;
            b.attackMs = attack;
            b.releaseMs = release;
            b.ratio = 4.0f;
            return b;
        }

        std::vector<Preset> build()
        {
            std::vector<Preset> v;

            {   // jerk: blown-out lo-fi, mids pushed, top "sheen" pulled down, heavy drive
                Preset p;
                p.name = "Nettspend";
                p.tag = u ("jerk \xc2\xb7 \xd0\xb2\xd0\xbe\xd0\xba\xd0\xb0\xd0\xbb");
                p.description = u ("\xd0\x9f\xd0\xb5\xd1\x80\xd0\xb5\xd0\xb3\xd1\x80\xd1\x83\xd0\xb6\xd0\xb5\xd0\xbd\xd0\xbd\xd1\x8b\xd0\xb9 lo-fi: \xd1\x81\xd0\xb5\xd1\x80\xd0\xb5\xd0\xb4\xd0\xb8\xd0\xbd\xd0\xb0 \xd0\xb2\xd0\xbf\xd0\xb5\xd1\x80\xd1\x91\xd0\xb4, \xd0\xb2\xd0\xb5\xd1\x80\xd1\x85\xd0\xbd\xd0\xb8\xd0\xb9 \xd0\xb1\xd0\xbb\xd0\xb5\xd1\x81\xd0\xba \xd0\xbf\xd1\x80\xd0\xb8\xd0\xb3\xd0\xbb\xd1\x83\xd1\x88\xd1\x91\xd0\xbd, \xd0\xb6\xd0\xb8\xd1\x80\xd0\xbd\xd1\x8b\xd0\xb9 \xd0\xb4\xd1\x80\xd0\xb0\xd0\xb9\xd0\xb2");
                p.bands = { cut (120.0f, 18.0f), bell (300.0f, -3.0f, 1.0f), bell (1400.0f, 4.0f, 0.8f),
                            bell (3500.0f, 2.0f, 1.2f), highShelf (9000.0f, -4.0f), highCut (14000.0f, 12.0f) };
                p.character = 4;                               // Tape
                p.rage = true; p.rageAmount = 45.0f; p.rageMix = 55.0f; p.rageOut = -3.0f;
                p.outGain = -1.0f;
                p.colour = juce::Colour (0xffff4fa3);
                v.push_back (p);
            }
            {   // rage: bright and urgent, upper-mid energy, clipped, top kept in check
                Preset p;
                p.name = "Lildrughill";
                p.tag = u ("rage \xc2\xb7 \xd0\xb2\xd0\xbe\xd0\xba\xd0\xb0\xd0\xbb");
                p.description = u ("\xd0\xaf\xd1\x80\xd0\xba\xd0\xb8\xd0\xb9 \xd0\xb8 \xd1\x81\xd0\xb6\xd0\xb0\xd1\x82\xd1\x8b\xd0\xb9: \xd1\x8d\xd0\xbd\xd0\xb5\xd1\x80\xd0\xb3\xd0\xb8\xd1\x8f \xd0\xb2\xd0\xb5\xd1\x80\xd1\x85\xd0\xbd\xd0\xb5\xd0\xb9 \xd1\x81\xd0\xb5\xd1\x80\xd0\xb5\xd0\xb4\xd0\xb8\xd0\xbd\xd1\x8b, \xd0\xbb\xd1\x91\xd0\xb3\xd0\xba\xd0\xb8\xd0\xb9 \xd0\xba\xd0\xbb\xd0\xb8\xd0\xbf, \xd0\xb2\xd0\xb5\xd1\x80\xd1\x85 \xd0\xbf\xd0\xbe\xd0\xb4 \xd0\xba\xd0\xbe\xd0\xbd\xd1\x82\xd1\x80\xd0\xbe\xd0\xbb\xd0\xb5\xd0\xbc");
                p.bands = { cut (100.0f, 24.0f), bell (250.0f, -2.5f, 1.2f), bell (550.0f, -2.0f, 2.0f),
                            bell (3000.0f, 3.5f, 0.9f), deEss (7000.0f, 3.0f, -5.0f, -38.0f),
                            highShelf (12000.0f, 2.5f), highCut (18000.0f, 12.0f) };
                p.character = 3;                               // Tube
                p.rage = true; p.rageAmount = 25.0f; p.rageMix = 40.0f; p.rageOut = -2.0f;
                p.colour = juce::Colour (0xffff3b3b);
                v.push_back (p);
            }
            {   // underground trap: dense and forward, chest in the low mids, 2 kHz for words
                Preset p;
                p.name = "Fendiglock";
                p.tag = u ("underground trap \xc2\xb7 \xd0\xb2\xd0\xbe\xd0\xba\xd0\xb0\xd0\xbb");
                p.description = u ("\xd0\x9f\xd0\xbb\xd0\xbe\xd1\x82\xd0\xbd\xd1\x8b\xd0\xb9 \xd0\xb8 \xd0\xbd\xd0\xb0\xd0\xbf\xd0\xbe\xd1\x80\xd0\xb8\xd1\x81\xd1\x82\xd1\x8b\xd0\xb9: \xd0\xb3\xd1\x80\xd1\x83\xd0\xb4\xd1\x8c \xd0\xb2 \xd0\xbd\xd0\xb8\xd0\xb7\xd0\xba\xd0\xbe\xd0\xb9 \xd1\x81\xd0\xb5\xd1\x80\xd0\xb5\xd0\xb4\xd0\xb8\xd0\xbd\xd0\xb5, \xd1\x87\xd0\xb8\xd1\x82\xd0\xb0\xd0\xb5\xd0\xbc\xd0\xbe\xd1\x81\xd1\x82\xd1\x8c \xd0\xbd\xd0\xb0 2 \xd0\xba\xd0\x93\xd1\x86, \xd0\xb1\xd0\xb5\xd0\xb7 \xd0\xbb\xd0\xb8\xd1\x88\xd0\xbd\xd0\xb5\xd0\xb3\xd0\xbe \xd0\xb2\xd0\xbe\xd0\xb7\xd0\xb4\xd1\x83\xd1\x85\xd0\xb0");
                p.bands = { cut (90.0f, 12.0f), bell (180.0f, 2.0f, 1.0f), bell (400.0f, -3.0f, 1.5f),
                            bell (2200.0f, 3.0f, 1.0f), deEss (6000.0f, 2.5f, -4.0f, -36.0f), highShelf (10000.0f, 1.5f) };
                p.character = 2;                               // Warm
                p.colour = juce::Colour (0xffffb347);
                v.push_back (p);
            }
            {   // laid-back, slightly "fried": warm, soft top, tape colour
                Preset p;
                p.name = "Protect";
                p.tag = u ("laid-back \xc2\xb7 \xd0\xb2\xd0\xbe\xd0\xba\xd0\xb0\xd0\xbb");
                p.description = u ("\xd0\xa0\xd0\xb0\xd1\x81\xd1\x81\xd0\xbb\xd0\xb0\xd0\xb1\xd0\xbb\xd0\xb5\xd0\xbd\xd0\xbd\xd1\x8b\xd0\xb9 \xd0\xb8 \xd1\x82\xd1\x91\xd0\xbf\xd0\xbb\xd1\x8b\xd0\xb9, \xd1\x81\xd0\xbb\xd0\xb5\xd0\xb3\xd0\xba\xd0\xb0 \xd0\xbf\xd1\x80\xd0\xbe\xd0\xb6\xd0\xb0\xd1\x80\xd0\xb5\xd0\xbd\xd0\xbd\xd1\x8b\xd0\xb9: \xd0\xbc\xd1\x8f\xd0\xb3\xd0\xba\xd0\xb8\xd0\xb9 \xd0\xb2\xd0\xb5\xd1\x80\xd1\x85 \xd0\xb8 \xd0\xbf\xd0\xbb\xd1\x91\xd0\xbd\xd0\xbe\xd1\x87\xd0\xbd\xd1\x8b\xd0\xb9 \xd1\x86\xd0\xb2\xd0\xb5\xd1\x82");
                p.bands = { cut (70.0f, 12.0f), bell (150.0f, 2.0f, 0.8f), bell (350.0f, -2.5f, 1.0f),
                            bell (1800.0f, 1.5f, 1.0f), highShelf (8000.0f, -2.0f), highCut (12000.0f, 12.0f) };
                p.character = 4;                               // Tape
                p.colour = juce::Colour (0xff7fd1ff);
                v.push_back (p);
            }
            {   // melodic underground trap: clean, polished, airy
                Preset p;
                p.name = "Pradabagshawty";
                p.tag = u ("melodic trap \xc2\xb7 \xd0\xb2\xd0\xbe\xd0\xba\xd0\xb0\xd0\xbb");
                p.description = u ("\xd0\x9c\xd0\xb5\xd0\xbb\xd0\xbe\xd0\xb4\xd0\xb8\xd1\x87\xd0\xbd\xd1\x8b\xd0\xb9 \xd0\xb8 \xd1\x87\xd0\xb8\xd1\x81\xd1\x82\xd1\x8b\xd0\xb9: \xd1\x83\xd0\xb1\xd1\x80\xd0\xb0\xd0\xbd\xd0\xb0 \xd0\xbc\xd1\x83\xd1\x82\xd1\x8c, \xd0\xbf\xd1\x80\xd0\xb8\xd1\x81\xd1\x83\xd1\x82\xd1\x81\xd1\x82\xd0\xb2\xd0\xb8\xd0\xb5 \xd0\xbd\xd0\xb0 4 \xd0\xba\xd0\x93\xd1\x86, \xd0\xb4\xd0\xb5-\xd1\x8d\xd1\x81\xd1\x81\xd0\xb5\xd1\x80 \xd0\xb8 \xd0\xbc\xd0\xbd\xd0\xbe\xd0\xb3\xd0\xbe \xd0\xb2\xd0\xbe\xd0\xb7\xd0\xb4\xd1\x83\xd1\x85\xd0\xb0");
                p.bands = { cut (110.0f, 24.0f), bell (280.0f, -3.0f, 1.2f), bell (800.0f, -2.0f, 2.0f),
                            bell (4000.0f, 2.5f, 1.0f), deEss (6500.0f, 3.0f, -5.0f, -38.0f), highShelf (12000.0f, 3.5f) };
                p.character = 1;                               // Subtle
                p.colour = juce::Colour (0xffc9a2ff);
                v.push_back (p);
            }
            {   // jerk, thinner and more digital: narrow band, pushed mids, brittle top
                Preset p;
                p.name = "Xaviersobased";
                p.tag = u ("jerk \xc2\xb7 \xd0\xb2\xd0\xbe\xd0\xba\xd0\xb0\xd0\xbb");
                p.description = u ("\xd0\xa2\xd0\xbe\xd0\xbd\xd0\xba\xd0\xb8\xd0\xb9, \xd1\x81\xd0\xb6\xd0\xb0\xd1\x82\xd1\x8b\xd0\xb9 \xd0\xb8 \xd1\x86\xd0\xb8\xd1\x84\xd1\x80\xd0\xbe\xd0\xb2\xd0\xbe\xd0\xb9: \xd1\x83\xd0\xb7\xd0\xba\xd0\xb0\xd1\x8f \xd0\xbf\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81\xd0\xb0, \xd0\xb2\xd1\x8b\xd0\xbf\xd0\xb8\xd1\x80\xd0\xb0\xd1\x8e\xd1\x89\xd0\xb0\xd1\x8f \xd1\x81\xd0\xb5\xd1\x80\xd0\xb5\xd0\xb4\xd0\xb8\xd0\xbd\xd0\xb0, \xd1\x85\xd1\x80\xd1\x83\xd0\xbf\xd0\xba\xd0\xb8\xd0\xb9 \xd0\xb2\xd0\xb5\xd1\x80\xd1\x85");
                p.bands = { cut (200.0f, 24.0f), bell (900.0f, 3.0f, 1.0f), bell (2500.0f, 4.0f, 1.2f), highCut (11000.0f, 24.0f) };
                p.character = 3;
                p.rage = true; p.rageAmount = 20.0f; p.rageMix = 30.0f; p.rageOut = -1.5f;
                p.colour = juce::Colour (0xff9dff6a);
                v.push_back (p);
            }
            {   // rage: lean low mids so the 808 breathes, small presence and air lifts, gritty
                Preset p;
                p.name = "Yeat";
                p.tag = u ("rage \xc2\xb7 \xd0\xb2\xd0\xbe\xd0\xba\xd0\xb0\xd0\xbb");
                p.description = u ("\xd0\xa5\xd1\x83\xd0\xb4\xd0\xb0\xd1\x8f \xd0\xbd\xd0\xb8\xd0\xb7\xd0\xba\xd0\xb0\xd1\x8f \xd1\x81\xd0\xb5\xd1\x80\xd0\xb5\xd0\xb4\xd0\xb8\xd0\xbd\xd0\xb0, \xd1\x87\xd1\x82\xd0\xbe\xd0\xb1\xd1\x8b \xd0\xb4\xd1\x8b\xd1\x88\xd0\xb0\xd0\xbb 808, \xd0\xbd\xd0\xb5\xd0\xbc\xd0\xbd\xd0\xbe\xd0\xb3\xd0\xbe \xd0\xbf\xd1\x80\xd0\xb8\xd1\x81\xd1\x83\xd1\x82\xd1\x81\xd1\x82\xd0\xb2\xd0\xb8\xd1\x8f \xd0\xb8 \xd0\xb2\xd0\xbe\xd0\xb7\xd0\xb4\xd1\x83\xd1\x85\xd0\xb0, \xd0\xb7\xd0\xb5\xd1\x80\xd0\xbd\xd0\xb8\xd1\x81\xd1\x82\xd1\x8b\xd0\xb9 \xd0\xb4\xd1\x80\xd0\xb0\xd0\xb9\xd0\xb2");
                p.bands = { cut (100.0f, 18.0f), bell (300.0f, -3.0f, 1.0f), bell (3500.0f, 1.0f, 1.0f),
                            deEss (7000.0f, 3.0f, -4.0f, -38.0f), highShelf (11000.0f, 1.0f) };
                p.character = 3;
                p.rage = true; p.rageAmount = 30.0f; p.rageMix = 35.0f; p.rageOut = -2.0f;
                p.colour = juce::Colour (0xffff7a3d);
                v.push_back (p);
            }
            {   // effect: telephone band-pass with drive for ad-libs and transitions
                Preset p;
                p.name = u ("\xd0\xa2\xd0\xb5\xd0\xbb\xd0\xb5\xd1\x84\xd0\xbe\xd0\xbd \xd0\xb4\xd0\xbb\xd1\x8f \xd1\x8d\xd0\xb4\xd0\xbb\xd0\xb8\xd0\xb1\xd0\xbe\xd0\xb2");
                p.tag = u ("\xd1\x8d\xd1\x84\xd1\x84\xd0\xb5\xd0\xba\xd1\x82 \xc2\xb7 \xd1\x8d\xd0\xb4\xd0\xbb\xd0\xb8\xd0\xb1\xd1\x8b");
                p.description = u ("\xd0\x9f\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81\xd0\xb0 300 \xd0\x93\xd1\x86 \xe2\x80\x93 3 \xd0\xba\xd0\x93\xd1\x86 \xd1\x81 \xd0\xbf\xd0\xb5\xd1\x80\xd0\xb5\xd0\xb3\xd1\x80\xd1\x83\xd0\xb7\xd0\xbe\xd0\xbc: \xd0\xb4\xd0\xbb\xd1\x8f \xd1\x8d\xd0\xb4\xd0\xbb\xd0\xb8\xd0\xb1\xd0\xbe\xd0\xb2 \xd0\xb8 \xd0\xbf\xd0\xb5\xd1\x80\xd0\xb5\xd1\x85\xd0\xbe\xd0\xb4\xd0\xbe\xd0\xb2 \xd0\xbf\xd0\xb5\xd1\x80\xd0\xb5\xd0\xb4 \xd0\xb4\xd1\x80\xd0\xbe\xd0\xbf\xd0\xbe\xd0\xbc");
                p.bands = { cut (300.0f, 24.0f), highCut (3000.0f, 24.0f), bell (1500.0f, 3.0f, 1.0f) };
                p.character = 3;
                p.rage = true; p.rageAmount = 35.0f; p.rageMix = 60.0f; p.rageOut = -3.0f;
                p.colour = juce::Colour (0xffe6e6e6);
                v.push_back (p);
            }
            return v;
        }

        void setParam (UhudshaizerAudioProcessor& proc, const juce::String& id, float value)
        {
            if (auto* prm = proc.apvts.getParameter (id))
                prm->setValueNotifyingHost (prm->convertTo0to1 (value));
        }
    }

    const std::vector<Preset>& all()
    {
        static const std::vector<Preset> presets = build();
        return presets;
    }

    void apply (UhudshaizerAudioProcessor& proc, const Preset& p)
    {
        proc.applyBands (p.bands, true);        // starts the undo step; the rest joins it
        setParam (proc, ID::character, (float) p.character);
        setParam (proc, ID::outputGain, p.outGain);
        setParam (proc, ID::rageAmount, p.rageAmount);
        setParam (proc, ID::rageMix, p.rageMix);
        setParam (proc, ID::rageOutput, p.rageOut);
        setParam (proc, ID::rageRandom, 0.0f);
        setParam (proc, ID::rageOn, p.rage ? 1.0f : 0.0f);
    }
}
