#pragma once

#include "LookAndFeel.h"
#include "../PluginProcessor.h"

namespace uhud::gui
{
    class FloatingPanel : public juce::Component
    {
    public:
        FloatingPanel (const juce::String& title);
        void paint (juce::Graphics&) override;
        std::function<void()> onClose;

    protected:
        juce::Rectangle<int> content() const { return getLocalBounds().reduced (14).withTrimmedTop (30); }
        IconButton closeButton { "Close", IconButton::Icon::Close };
        juce::String title;
        void layoutClose() { closeButton.setBounds (getWidth() - 36, 8, 26, 26); }
    };

    class MatchPanel : public FloatingPanel, private juce::Timer
    {
    public:
        MatchPanel (UhudshaizerAudioProcessor&);
        ~MatchPanel() override;
        void resized() override;
        void paint (juce::Graphics&) override;
        void visibilityChanged() override;

    private:
        void timerCallback() override;
        void refreshInstances();

        UhudshaizerAudioProcessor& processor;
        juce::TextButton captureButton { "Start capture" }, loadButton { "Load reference file..." }, applyButton { "Apply EQ Match" };
        juce::ComboBox instanceBox, smoothingBox;
        juce::Slider amount, bandCount;
        juce::String status;
        std::unique_ptr<juce::FileChooser> chooser;
        std::vector<int> instanceIds;
    };

    class InstancePanel : public FloatingPanel, private juce::Timer
    {
    public:
        InstancePanel (UhudshaizerAudioProcessor&);
        ~InstancePanel() override;
        void resized() override;
        void paint (juce::Graphics&) override;
        void visibilityChanged() override;

        std::function<void (int)> onOverlayChanged;     // instance id or -1
        int getOverlay() const noexcept { return overlayId; }

    private:
        void timerCallback() override;
        void rebuild();

        UhudshaizerAudioProcessor& processor;
        juce::ToggleButton collisionToggle { "Collision detection" };
        juce::OwnedArray<juce::TextButton> rows, refButtons;
        std::vector<InstanceRegistry::Entry> entries;
        int overlayId = -1;
    };

    class HelpOverlay : public juce::Component
    {
    public:
        HelpOverlay();
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { setVisible (false); }
    };
}
