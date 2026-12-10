#include "InstanceRegistry.h"

namespace uhud
{
    int InstanceRegistry::registerInstance (juce::AudioProcessor* owner)
    {
        const juce::ScopedLock sl (lock);
        Entry e;
        e.processor = owner;
        e.id = nextId++;
        e.name = "Uhudshaizer #" + juce::String (e.id);
        entries.push_back (e);
        return e.id;
    }

    void InstanceRegistry::unregisterInstance (int id)
    {
        const juce::ScopedLock sl (lock);
        entries.erase (std::remove_if (entries.begin(), entries.end(), [id] (auto& e) { return e.id == id; }), entries.end());
    }

    void InstanceRegistry::update (int id, const juce::String& name, const std::vector<float>& spectrum, const std::vector<float>& eqCurve)
    {
        const juce::ScopedLock sl (lock);
        for (auto& e : entries)
            if (e.id == id)
            {
                if (name.isNotEmpty()) e.name = name;
                e.spectrum = spectrum;
                e.eqCurve = eqCurve;
                e.lastUpdate = juce::Time::getMillisecondCounterHiRes();
            }
    }

    std::vector<InstanceRegistry::Entry> InstanceRegistry::getOthers (int selfId) const
    {
        const juce::ScopedLock sl (lock);
        std::vector<Entry> out;
        for (auto& e : entries)
            if (e.id != selfId) out.push_back (e);
        return out;
    }

    bool InstanceRegistry::getEntry (int id, Entry& out) const
    {
        const juce::ScopedLock sl (lock);
        for (auto& e : entries)
            if (e.id == id) { out = e; return true; }
        return false;
    }
}
