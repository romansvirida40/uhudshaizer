#pragma once

#include <JuceHeader.h>
#include <array>

namespace uhud
{
    // MIDI Learn: CC -> parameter mapping.
    // Audio thread: reads incoming CCs, completes a pending "learn", queues value changes into a
    // lock-free FIFO. Message thread: applies the queued values with setValueNotifyingHost (so the
    // host records automation and the GUI follows).
    class MidiLearn
    {
    public:
        explicit MidiLearn (juce::AudioProcessor& p);

        // audio thread
        void processMidi (const juce::MidiBuffer& midi) noexcept;

        // message thread
        void armLearn (int parameterIndex) noexcept { learnTarget.store (parameterIndex); }
        void cancelLearn() noexcept { learnTarget.store (-1); }
        int getLearnTarget() const noexcept { return learnTarget.load(); }
        bool isLearnModeEnabled() const noexcept { return learnMode.load(); }
        void setLearnModeEnabled (bool b) noexcept { learnMode.store (b); if (! b) cancelLearn(); }

        void clearAll() noexcept;
        void clearParameter (int parameterIndex) noexcept;
        int getCCForParameter (int parameterIndex) const noexcept;
        std::vector<std::pair<int, int>> getMappings() const;     // (cc, parameter index)

        void dispatchPending();   // call from a message-thread timer

        juce::ValueTree toValueTree() const;
        void fromValueTree (const juce::ValueTree& t);

    private:
        juce::AudioProcessor& processor;
        std::array<std::atomic<int>, 128> ccToParam;
        std::atomic<int> learnTarget { -1 };
        std::atomic<bool> learnMode { false };

        struct Event { int param; float value; };
        juce::AbstractFifo fifo { 512 };
        std::array<Event, 512> events {};
    };
}
