#pragma once

#include "LookAndFeel.h"
#include "../PluginProcessor.h"

namespace uhud::gui
{
    // Controls of the selected band: type, slope, frequency, gain, Q, dynamics, stereo, solo, bypass.
    // Every knob also accepts typed values (click the value text).
    class BandPanel : public juce::Component,
                      private juce::AudioProcessorValueTreeState::Listener
    {
    public:
        explicit BandPanel (UhudshaizerAudioProcessor&);
        ~BandPanel() override;

        void setBand (int band);
        int getBand() const noexcept { return band; }

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;

        std::function<void()> onBandDeleted;
        std::function<void()> onUserTyped;

    private:
        void parameterChanged (const juce::String& id, float value) override;
        void updateEnablement();
        void layoutKnob (juce::Slider&, juce::Rectangle<int>);

        using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
        using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
        using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

        UhudshaizerAudioProcessor& processor;
        int band = -1;

        juce::ComboBox typeBox, stereoBox, contentBox;
        juce::Slider slope;
        juce::Slider freq, gain, q, range, thresh, ratio, attack, release;
        juce::TextButton dynButton { "DYNAMIC" }, spectralButton { "SPECTRAL" }, soloButton { "SOLO" }, bypassButton { "BYPASS" },
                         scButton { "EXT SIDECHAIN" }, belowButton { "ABOVE" };
        IconButton deleteButton { "Delete band", IconButton::Icon::Trash };

        std::unique_ptr<ComboAtt> typeAtt, stereoAtt, contentAtt;
        std::unique_ptr<SliderAtt> slopeAtt;
        std::unique_ptr<SliderAtt> freqAtt, gainAtt, qAtt, rangeAtt, threshAtt, ratioAtt, attackAtt, releaseAtt;
        std::unique_ptr<ButtonAtt> dynAtt, spectralAtt, soloAtt, bypassAtt, scAtt, belowAtt;

        juce::Rectangle<int> leftBlock, knobBlock, dynBlock, rightBlock;
    };
}
