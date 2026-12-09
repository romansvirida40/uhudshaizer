#pragma once

#include "LookAndFeel.h"
#include "../PluginProcessor.h"

namespace uhud::gui
{
    class BottomBar : public juce::Component
    {
    public:
        explicit BottomBar (UhudshaizerAudioProcessor&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void refresh (float outputDb);       // meters / labels, at frame rate

        static void showAnalyzerMenu (UhudshaizerAudioProcessor&, juce::Component* target, std::function<void()> onChange);

    private:
        void showMidiMenu();
        void updateAnalyzerText();

        UhudshaizerAudioProcessor& processor;
        juce::TextButton midiButton { "MIDI Learn" }, analyzerButton { "Analyzer: Pre+Post" };
        juce::ComboBox modeBox, characterBox, oversamplingBox;
        juce::Slider outGain, outPan;
        juce::TextButton phaseButton { juce::String (juce::CharPointer_UTF8 ("\xc3\x98")) }, autoGainButton { "Auto Gain" };
        IconButton bypassButton { "Bypass", IconButton::Icon::Power };
        juce::Label latencyLabel, inLabel, outLabel;

        using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
        using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
        using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
        std::unique_ptr<ComboAtt> modeAtt, characterAtt, osAtt;
        std::unique_ptr<SliderAtt> gainAtt, panAtt;
        std::unique_ptr<ButtonAtt> phaseAtt, autoAtt, bypassAtt;

        float inDb = -100.0f, outDb = -100.0f;
    };
}
