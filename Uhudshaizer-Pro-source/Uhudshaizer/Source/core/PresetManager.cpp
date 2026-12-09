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

    void PresetManager::applyTree (const juce::ValueTree& t)
    {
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
        if (auto xml = apvts.copyState().createXml())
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
        auto set = [&t] (const juce::String& id, float value)
        {
            juce::ValueTree p ("PARAM");
            p.setProperty ("id", id, nullptr);
            p.setProperty ("value", value, nullptr);
            t.appendChild (p, nullptr);
        };
        struct B { FilterType type; float f, g, q; int slope; StereoMode st; };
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
                set (ID::band (i, ID::slope), (float) b.slope);
                set (ID::band (i, ID::stereo), (float) (int) b.st);
                ++i;
            }
        };

        if (name == "Vocal Presence")
            bands ({ { FilterType::HighPass, 90, 0, 0.71f, 3, StereoMode::Stereo },
                     { FilterType::Bell, 300, -2.5f, 1.2f, 1, StereoMode::Stereo },
                     { FilterType::Bell, 3200, 3.0f, 0.9f, 1, StereoMode::Stereo },
                     { FilterType::HighShelf, 11000, 2.5f, 0.7f, 1, StereoMode::Stereo } });
        else if (name == "Kick Tighten")
            bands ({ { FilterType::HighPass, 30, 0, 0.71f, 3, StereoMode::Stereo },
                     { FilterType::Bell, 62, 3.0f, 1.4f, 1, StereoMode::Stereo },
                     { FilterType::Bell, 380, -5.0f, 2.0f, 1, StereoMode::Stereo },
                     { FilterType::Bell, 3500, 2.5f, 1.5f, 1, StereoMode::Stereo } });
        else if (name == "Master Air")
            bands ({ { FilterType::HighPass, 22, 0, 0.71f, 4, StereoMode::Side },
                     { FilterType::LowShelf, 120, -1.5f, 0.7f, 1, StereoMode::Side },
                     { FilterType::TiltShelf, 1000, 1.0f, 0.7f, 1, StereoMode::Stereo },
                     { FilterType::HighShelf, 14000, 1.5f, 0.7f, 1, StereoMode::Stereo } });
        else if (name == "Mud Cut")
            bands ({ { FilterType::Bell, 250, -4.0f, 1.0f, 1, StereoMode::Stereo },
                     { FilterType::Bell, 500, -2.0f, 1.5f, 1, StereoMode::Stereo } });
        else if (name == "Telephone")
            bands ({ { FilterType::HighPass, 400, 0, 0.71f, 3, StereoMode::Stereo },
                     { FilterType::Bell, 1500, 6.0f, 1.0f, 1, StereoMode::Stereo },
                     { FilterType::LowPass, 3400, 0, 0.71f, 3, StereoMode::Stereo } });
        else if (name == "Reference Look")   // the look of the design reference
            bands ({ { FilterType::HighPass, 32, 0, 0.71f, 1, StereoMode::Stereo },
                     { FilterType::Bell, 92, 3.5f, 1.0f, 1, StereoMode::Stereo },
                     { FilterType::Bell, 460, -6.5f, 2.0f, 1, StereoMode::Stereo },
                     { FilterType::Bell, 1234, 6.0f, 1.2f, 1, StereoMode::Stereo },
                     { FilterType::Bell, 4800, -2.0f, 2.5f, 1, StereoMode::Stereo },
                     { FilterType::HighShelf, 15000, 3.0f, 0.7f, 1, StereoMode::Stereo } });
        return t;
    }

    void PresetManager::ensureFactoryPresets()
    {
        auto folder = getPresetFolder();
        if (! folder.createDirectory()) return;
        for (auto name : { "Vocal Presence", "Kick Tighten", "Master Air", "Mud Cut", "Telephone", "Reference Look" })
        {
            auto f = folder.getChildFile (juce::String (name) + extension);
            if (f.existsAsFile()) continue;
            if (auto xml = makeFactory (name).createXml())
                xml->writeTo (f);
        }
    }
}
