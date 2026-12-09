#include "MidiLearn.h"

namespace uhud
{
    MidiLearn::MidiLearn (juce::AudioProcessor& p) : processor (p)
    {
        for (auto& c : ccToParam) c.store (-1);
    }

    void MidiLearn::processMidi (const juce::MidiBuffer& midi) noexcept
    {
        for (const auto meta : midi)
        {
            const auto msg = meta.getMessage();
            if (! msg.isController()) continue;

            const int cc = msg.getControllerNumber();
            if (cc < 0 || cc > 127) continue;

            const int target = learnTarget.load();
            if (target >= 0)
            {
                // a CC can only drive one parameter, a parameter only one CC
                for (auto& c : ccToParam)
                    if (c.load() == target) c.store (-1);
                ccToParam[(size_t) cc].store (target);
                learnTarget.store (-1);
            }

            const int param = ccToParam[(size_t) cc].load();
            if (param < 0) continue;

            int s1, n1, s2, n2;
            fifo.prepareToWrite (1, s1, n1, s2, n2);
            if (n1 > 0)
                events[(size_t) s1] = { param, (float) msg.getControllerValue() / 127.0f };
            fifo.finishedWrite (n1);
        }
    }

    void MidiLearn::dispatchPending()
    {
        auto& params = processor.getParameters();
        int s1, n1, s2, n2;
        fifo.prepareToRead (fifo.getNumReady(), s1, n1, s2, n2);

        // coalesce: only the last value per parameter matters
        std::map<int, float> latest;
        for (int i = 0; i < n1; ++i) latest[events[(size_t) (s1 + i)].param] = events[(size_t) (s1 + i)].value;
        for (int i = 0; i < n2; ++i) latest[events[(size_t) (s2 + i)].param] = events[(size_t) (s2 + i)].value;
        fifo.finishedRead (n1 + n2);

        for (auto& [index, value] : latest)
            if (juce::isPositiveAndBelow (index, params.size()))
            {
                auto* p = params[index];
                p->beginChangeGesture();
                p->setValueNotifyingHost (value);
                p->endChangeGesture();
            }
    }

    void MidiLearn::clearAll() noexcept
    {
        for (auto& c : ccToParam) c.store (-1);
    }

    void MidiLearn::clearParameter (int parameterIndex) noexcept
    {
        for (auto& c : ccToParam)
            if (c.load() == parameterIndex) c.store (-1);
    }

    int MidiLearn::getCCForParameter (int parameterIndex) const noexcept
    {
        for (int cc = 0; cc < 128; ++cc)
            if (ccToParam[(size_t) cc].load() == parameterIndex) return cc;
        return -1;
    }

    std::vector<std::pair<int, int>> MidiLearn::getMappings() const
    {
        std::vector<std::pair<int, int>> m;
        for (int cc = 0; cc < 128; ++cc)
            if (const int p = ccToParam[(size_t) cc].load(); p >= 0)
                m.emplace_back (cc, p);
        return m;
    }

    juce::ValueTree MidiLearn::toValueTree() const
    {
        juce::ValueTree t ("MidiLearn");
        auto& params = processor.getParameters();
        for (auto [cc, p] : getMappings())
        {
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (params[p]))
            {
                juce::ValueTree m ("Map");
                m.setProperty ("cc", cc, nullptr);
                m.setProperty ("param", withId->getParameterID(), nullptr);
                t.appendChild (m, nullptr);
            }
        }
        return t;
    }

    void MidiLearn::fromValueTree (const juce::ValueTree& t)
    {
        clearAll();
        if (! t.isValid()) return;
        auto& params = processor.getParameters();
        for (auto m : t)
        {
            const int cc = m.getProperty ("cc", -1);
            const auto id = m.getProperty ("param").toString();
            if (! juce::isPositiveAndBelow (cc, 128)) continue;
            for (int i = 0; i < params.size(); ++i)
                if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (params[i]))
                    if (withId->getParameterID() == id)
                        ccToParam[(size_t) cc].store (i);
        }
    }
}
