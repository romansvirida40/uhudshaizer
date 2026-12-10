#pragma once

#include "../Parameters.h"

namespace uhud
{
    // Preset browser backend. Presets are XML files (*.uhpreset) in
    //   Windows: %APPDATA%\Uhudshaizer\Presets      macOS: ~/Library/Uhudshaizer/Presets
    // Factory presets are generated on first run. Message thread only.
    class PresetManager
    {
    public:
        explicit PresetManager (juce::AudioProcessorValueTreeState& state);

        static juce::File getPresetFolder();
        static constexpr const char* extension = ".uhpreset";
        static const juce::StringArray& factoryNames();

        juce::StringArray getPresetNames() const;
        juce::String getCurrentPresetName() const { return currentName; }
        void setCurrentPresetName (const juce::String& n) { currentName = n; }

        bool loadPreset (const juce::String& name);
        bool savePreset (const juce::String& name);
        bool deletePreset (const juce::String& name);
        void loadNext();
        void loadPrevious();
        void loadDefault();

        juce::String stateToString() const;                // for "Copy preset"
        bool stateFromString (const juce::String& xml);    // for "Paste preset"

        std::function<void()> onPresetLoaded;

    private:
        void ensureFactoryPresets();
        void applyTree (const juce::ValueTree& t);
        juce::ValueTree makeFactory (const juce::String& name) const;

        juce::AudioProcessorValueTreeState& apvts;
        juce::String currentName { "Default Setting" };
    };
}
