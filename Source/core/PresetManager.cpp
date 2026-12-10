#include "PresetManager.h"

namespace uhud
{
    PresetManager::PresetManager (juce::AudioProcessorValueTreeState& s) : apvts (s)
    {
        ensureFactoryPresets();
    }

    juce::File PresetManager::getPresetFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("Uhudshaizer").getChildFile ("Presets");
    }

    juce::StringArray PresetManager::getPresetNames() const
    {
        juce::StringArray names;
        for (auto& f : getPresetFolder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + extension))
            names.add (f.getFileNameWithoutExtension());
        names.sortNatural();
        names.removeString ("Default Setting");
        names.insert (0, "Default Setting");
        return names;
    }

    void PresetManager::applyTree (const juce::ValueTree& original)
    {
        auto t = original.createCopy();
        const bool oldFormat = ! t.hasProperty (stateVersionId);
        for (auto child : t)   // presets saved by older versions: slope index -> dB/oct
            if (child.hasType ("PARAM") && child.getProperty ("id").toString().endsWith ("_slope"))
                child.setProperty ("value", migrateSlopeValue ((float) child.getProperty ("value"), oldFormat), nullptr);

        // Start from defaults, then apply stored values (missing params -> default).
        for (auto* p : apvts.processor.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                float v = rp->getDefaultValue();
                for (auto child : t)
                    if (child.hasType ("PARAM") && child.getProperty ("id").toString() == rp->getParameterID())
                        v = rp->convertTo0to1 ((float) child.getProperty ("value"));
                if (rp->getParameterID() == ID::rageOn) continue;   // presets never toggle Rage Mode
                rp->beginChangeGesture();
                rp->setValueNotifyingHost (v);
                rp->endChangeGesture();
            }
    }

    bool PresetManager::loadPreset (const juce::String& name)
    {
        if (name == "Default Setting" && ! getPresetFolder().getChildFile (name + extension).existsAsFile())
        {
            loadDefault();
            return true;
        }
        auto file = getPresetFolder().getChildFile (name + extension);
        auto xml = juce::XmlDocument::parse (file);
        if (xml == nullptr) return false;
        auto tree = juce::ValueTree::fromXml (*xml);
        if (! tree.isValid()) return false;

        if (auto* um = apvts.undoManager) um->beginNewTransaction ("Load preset");
        applyTree (tree);
        currentName = name;
        if (onPresetLoaded) onPresetLoaded();
        return true;
    }

    bool PresetManager::savePreset (const juce::String& rawName)
    {
        const auto name = juce::File::createLegalFileName (rawName.trim());
        if (name.isEmpty()) return false;
        getPresetFolder().createDirectory();
        auto state = apvts.copyState();
        state.setProperty (stateVersionId, kStateVersion, nullptr);
        if (auto xml = state.createXml())
        {
            if (xml->writeTo (getPresetFolder().getChildFile (name + extension)))
            {
                currentName = name;
                return true;
            }
        }
        return false;
    }

    bool PresetManager::deletePreset (const juce::String& name)
    {
        return getPresetFolder().getChildFile (name + extension).deleteFile();
    }

    void PresetManager::loadNext()
    {
        auto names = getPresetNames();
        if (names.isEmpty()) return;
        const int idx = names.indexOf (currentName);
        loadPreset (names[(idx + 1) % names.size()]);
    }

    void PresetManager::loadPrevious()
    {
        auto names = getPresetNames();
        if (names.isEmpty()) return;
        const int idx = names.indexOf (currentName);
        loadPreset (names[(idx - 1 + names.size()) % names.size()]);
    }

    void PresetManager::loadDefault()
    {
        applyTree (makeFactory ("Default Setting"));
        currentName = "Default Setting";
        if (onPresetLoaded) onPresetLoaded();
    }

    juce::String PresetManager::stateToString() const
    {
        auto state = apvts.copyState();
        state.setProperty (stateVersionId, kStateVersion, nullptr);
        if (auto xml = state.createXml())
            return xml->toString();
        return {};
    }

    bool PresetManager::stateFromString (const juce::String& text)
    {
        auto xml = juce::XmlDocument::parse (text);
        if (xml == nullptr) return false;
        auto tree = juce::ValueTree::fromXml (*xml);
        if (! tree.hasType (apvts.state.getType())) return false;
        if (auto* um = apvts.undoManager) um->beginNewTransaction ("Paste preset");
        applyTree (tree);
        currentName = "Pasted";
        if (onPresetLoaded) onPresetLoaded();
        return true;
    }

    juce::ValueTree PresetManager::makeFactory (const juce::String& name) const
    {
        juce::ValueTree t (apvts.state.getType());
        t.setProperty (stateVersionId, kStateVersion, nullptr);
        auto set = [&t] (const juce::String& id, float value)
        {
            juce::ValueTree p ("PARAM");
            p.setProperty ("id", id, nullptr);
            p.setProperty ("value", value, nullptr);
            t.appendChild (p, nullptr);
        };
        struct B { FilterType type; float f, g, q; int slope; StereoMode st; float dynRange = 0.0f; float thresh = 0.0f; };
        auto bands = [&] (std::initializer_list<B> list)
        {
            int i = 0;
            for (auto& b : list)
            {
                set (ID::band (i, ID::used), 1.0f);
                set (ID::band (i, ID::type), (float) (int) b.type);
                set (ID::band (i, ID::freq), b.f);
                set (ID::band (i, ID::gain), b.g);
                set (ID::band (i, ID::q), b.q);
                set (ID::band (i, ID::slope), migrateSlopeValue ((float) b.slope, true));   // factory list uses the classic index notation
                set (ID::band (i, ID::stereo), (float) (int) b.st);
                if (b.dynRange != 0.0f)
                {
                    set (ID::band (i, ID::dynOn), 1.0f);
                    set (ID::band (i, ID::dynRange), b.dynRange);
                    set (ID::band (i, ID::threshold), b.thresh);
                    set (ID::band (i, ID::attack), 3.0f);
                    set (ID::band (i, ID::release), 60.0f);
                }
                ++i;
            }
        };
        using F = FilterType;
        const auto S = StereoMode::Stereo, M = StereoMode::Mid, Sd = StereoMode::Side;

        if (name == "Vocal - Presence")
            bands ({ { F::HighPass, 90, 0, 0.71f, 3, S }, { F::Bell, 300, -2.5f, 1.2f, 1, S },
                     { F::Bell, 3200, 3.0f, 0.9f, 1, S }, { F::HighShelf, 11000, 2.5f, 0.7f, 1, S } });
        else if (name == "Vocal - De-Ess")
            bands ({ { F::HighPass, 80, 0, 0.71f, 3, S }, { F::Bell, 6500, 0.0f, 3.0f, 1, S, -8.0f, -32.0f },
                     { F::Bell, 9000, 0.0f, 2.5f, 1, S, -5.0f, -36.0f } });
        else if (name == "Vocal - Tame Boxiness")
            bands ({ { F::HighPass, 100, 0, 0.71f, 3, S }, { F::Bell, 450, 0.0f, 2.0f, 1, S, -5.0f, -30.0f },
                     { F::Bell, 2500, 1.5f, 1.0f, 1, S } });
        else if (name == "Bass - Tight Low End")
            bands ({ { F::HighPass, 32, 0, 0.71f, 4, S }, { F::Bell, 70, 2.5f, 1.2f, 1, S },
                     { F::Bell, 250, -3.0f, 1.5f, 1, S }, { F::Bell, 900, 2.0f, 1.0f, 1, S }, { F::LowPass, 6000, 0, 0.71f, 3, S } });
        else if (name == "Drums - Kick Punch")
            bands ({ { F::HighPass, 30, 0, 0.71f, 3, S }, { F::Bell, 62, 3.0f, 1.4f, 1, S },
                     { F::Bell, 380, -5.0f, 2.0f, 1, S }, { F::Bell, 3500, 2.5f, 1.5f, 1, S } });
        else if (name == "Drums - Snare Crack")
            bands ({ { F::HighPass, 80, 0, 0.71f, 3, S }, { F::Bell, 200, 2.0f, 1.5f, 1, S },
                     { F::Bell, 800, -3.0f, 2.0f, 1, S, -4.0f, -28.0f }, { F::HighShelf, 5000, 3.0f, 0.7f, 1, S } });
        else if (name == "Master - Air & Glue")
            bands ({ { F::HighPass, 22, 0, 0.71f, 4, Sd }, { F::LowShelf, 120, -1.5f, 0.7f, 1, Sd },
                     { F::TiltShelf, 1000, 1.0f, 0.7f, 1, S }, { F::HighShelf, 14000, 1.5f, 0.7f, 1, S } });
        else if (name == "Master - Mud Cut")
            bands ({ { F::Bell, 250, -2.0f, 1.0f, 1, M, -2.0f, -24.0f }, { F::Bell, 500, -1.5f, 1.5f, 1, S } });
        else if (name == "Podcast - Voice Clarity")
            bands ({ { F::HighPass, 80, 0, 0.71f, 4, S }, { F::Bell, 200, -2.0f, 1.0f, 1, S },
                     { F::Bell, 3000, 3.0f, 1.0f, 1, S }, { F::Bell, 7000, 0.0f, 3.0f, 1, S, -6.0f, -34.0f },
                     { F::LowPass, 15000, 0, 0.71f, 3, S } });
        else if (name == "FX - Telephone")
            bands ({ { F::HighPass, 400, 0, 0.71f, 3, S }, { F::Bell, 1500, 6.0f, 1.0f, 1, S },
                     { F::LowPass, 3400, 0, 0.71f, 3, S } });
        else if (name == "Reference Look")   // the look of the design reference
            bands ({ { F::HighPass, 32, 0, 0.71f, 1, S }, { F::Bell, 92, 3.5f, 1.0f, 1, S },
                     { F::Bell, 460, -6.5f, 2.0f, 1, S }, { F::Bell, 1234, 6.0f, 1.2f, 1, S },
                     { F::Bell, 4800, -2.0f, 2.5f, 1, S }, { F::HighShelf, 15000, 3.0f, 0.7f, 1, S } });
        return t;
    }

    const juce::StringArray& PresetManager::factoryNames()
    {
        static const juce::StringArray s { "Vocal - Presence", "Vocal - De-Ess", "Vocal - Tame Boxiness",
                                           "Bass - Tight Low End", "Drums - Kick Punch", "Drums - Snare Crack",
                                           "Master - Air & Glue", "Master - Mud Cut", "Podcast - Voice Clarity",
                                           "FX - Telephone", "Reference Look" };
        return s;
    }

    void PresetManager::ensureFactoryPresets()
    {
        auto folder = getPresetFolder();
        if (! folder.createDirectory()) return;
        for (auto name : factoryNames())
        {
            auto f = folder.getChildFile (juce::File::createLegalFileName (name) + extension);
            if (f.existsAsFile()) continue;
            if (auto xml = makeFactory (name).createXml())
                xml->writeTo (f);
        }
    }
}
