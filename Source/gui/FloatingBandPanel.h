#pragma once

#include "LookAndFeel.h"
#include "../PluginProcessor.h"

namespace uhud::gui
{
    // Compact editor that floats next to the selected node on the graph (Pro-Q 4 style):
    // shape, slope, stereo placement, FREQ / GAIN / Q, Dynamic, Sidechain, Solo, Bypass, Delete.
    class FloatingBandPanel : public juce::Component,
                              private juce::AudioProcessorValueTreeState::Listener
    {
    public:
        explicit FloatingBandPanel (UhudshaizerAudioProcessor&);
        ~FloatingBandPanel() override;

        void setBand (int band);
        int getBand() const noexcept { return band; }
        void setGroupSize (int n) { groupSize = n; repaint(); }

        void paint (juce::Graphics&) override;
        void resized() override;

        std::function<void()> onDelete;
        std::function<void()> onUserTyped;

        static constexpr int kWidth = 580, kHeight = 112;

    private:
        void parameterChanged (const juce::String&, float) override;
        void updateEnablement();

        using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
        using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
        using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

        UhudshaizerAudioProcessor& processor;
        int band = -1, groupSize = 1;

        juce::ComboBox typeBox, stereoBox, contentBox;
        juce::Slider slope;
        juce::Slider freq, gain, q;
        juce::TextButton dynButton { "DYN" }, scButton { "SC" }, soloButton { "SOLO" }, bypassButton { "BYP" };
        IconButton deleteButton { "Delete band", IconButton::Icon::Trash };

        std::unique_ptr<ComboAtt> typeAtt, stereoAtt, contentAtt;
        std::unique_ptr<SliderAtt> slopeAtt;
        std::unique_ptr<SliderAtt> freqAtt, gainAtt, qAtt;
        std::unique_ptr<ButtonAtt> dynAtt, scAtt, soloAtt, bypassAtt;
    };
}
