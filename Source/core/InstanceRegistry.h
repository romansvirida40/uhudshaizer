#pragma once

#include <JuceHeader.h>

namespace uhud
{
    // Process-wide list of Uhudshaizer instances (FL Studio loads plugins of a project in one
    // process unless they are bridged). Each instance publishes its name, post-EQ spectrum and
    // EQ curve; other instances can display them, use them as EQ-Match reference and run
    // collision (masking) detection against them. Message thread only.
    class InstanceRegistry
    {
    public:
        struct Entry
        {
            int id = 0;
            juce::String name;
            std::vector<float> spectrum;   // Analyzer::kDisplayPoints, dB (no tilt)
            std::vector<float> eqCurve;    // Analyzer::kDisplayPoints, dB
            double lastUpdate = 0.0;
            juce::AudioProcessor* processor = nullptr;   // valid on the message thread while registered
        };

        int registerInstance (juce::AudioProcessor* owner);
        void unregisterInstance (int id);
        void update (int id, const juce::String& name, const std::vector<float>& spectrum, const std::vector<float>& eqCurve);
        std::vector<Entry> getOthers (int selfId) const;
        bool getEntry (int id, Entry& out) const;

    private:
        juce::CriticalSection lock;
        std::vector<Entry> entries;
        int nextId = 1;
    };

    using SharedInstanceRegistry = juce::SharedResourcePointer<InstanceRegistry>;
}
