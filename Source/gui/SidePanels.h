#pragma once

#include "LookAndFeel.h"
#include "../PluginProcessor.h"
#include "../core/Assist.h"
#include "../core/Detect.h"
#include "../core/ArtistPresets.h"

namespace uhud::gui
{
    class FloatingPanel : public juce::Component
    {
    public:
        FloatingPanel (const juce::String& title);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        std::function<void()> onClose;

    protected:
        juce::ComponentDragger dragger;
        juce::ComponentBoundsConstrainer constrainer;
        bool draggingTitle = false;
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

    // Instance List: every other Uhudshaizer in the project with a live mini display of its curve and
    // spectrum, search, show/edit on this graph, pull / push bands, use as EQ Match reference.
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
        struct Row
        {
            int id = 0;
            std::unique_ptr<juce::TextButton> show, pull, push, ref;
            juce::Rectangle<int> thumb;
        };
        void timerCallback() override;
        void rebuild();
        void paintThumb (juce::Graphics&, juce::Rectangle<float>, const InstanceRegistry::Entry&) const;

        UhudshaizerAudioProcessor& processor;
        juce::ToggleButton collisionToggle { "Collision detection" };
        juce::TextEditor search;
        std::vector<Row> rows;
        std::vector<InstanceRegistry::Entry> entries;
        int overlayId = -1;
        juce::String status;
    };

    // Assist: resonance finder, unmasking against another instance, target profiles.
    class AssistPanel : public FloatingPanel, private juce::Timer
    {
    public:
        AssistPanel (UhudshaizerAudioProcessor&);
        ~AssistPanel() override;
        void resized() override;
        void paint (juce::Graphics&) override;
        void visibilityChanged() override;

        std::function<void (std::vector<Analyzer::Peak>)> onResonancesChanged;

    private:
        void timerCallback() override;
        std::vector<float> currentSpectrumNoTilt (Analyzer::Source) const;

        UhudshaizerAudioProcessor& processor;
        juce::OwnedArray<juce::TextButton> fixButtons;
        juce::TextButton fixAllButton { "Fix all" }, unmaskButton { "Make room" }, profileButton { "Match to profile" };
        juce::ComboBox instanceBox, profileBox;
        std::vector<int> instanceIds;
        std::vector<Assist::Resonance> rows;
        juce::String status;
        juce::Rectangle<int> resArea, unmaskArea, profileArea;
    };

    // DETECT: listens to a few seconds of the input, finds what is too loud or missing for the chosen
    // kind of sound and proposes bands. Suggestions are also drawn on the graph (click there to apply).
    class DetectPanel : public FloatingPanel, private juce::Timer
    {
    public:
        static constexpr double kListenSeconds = 5.0;

        DetectPanel (UhudshaizerAudioProcessor&);
        ~DetectPanel() override;
        void resized() override;
        void paint (juce::Graphics&) override;
        void visibilityChanged() override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;

        std::function<void (const std::vector<Detect::Suggestion>&, int highlighted)> onSuggestionsChanged;

        void startListening();
        bool isListening() const noexcept { return listening; }
        void applySuggestion (int index);
        void applyAll();
        void setHighlight (int index);
        const std::vector<Detect::Suggestion>& getSuggestions() const noexcept { return suggestions; }
        void setInputSpectrum (std::vector<float> spectrumDb);     // used after listening (and by tests)

    private:
        void timerCallback() override;
        void reanalyse (bool force);
        void rebuildRows();
        void notify();
        Detect::Options options() const;
        juce::Rectangle<int> rowBounds (int index) const;

        UhudshaizerAudioProcessor& processor;
        juce::ComboBox sourceBox;
        juce::Slider amount;
        juce::TextButton listenButton, applyAllButton;
        juce::OwnedArray<juce::TextButton> applyButtons;
        std::vector<Detect::Suggestion> suggestions;
        std::vector<float> input;
        Analyzer::Temporal temporal;
        juce::String signature, status;
        bool listening = false;
        double progress = 0.0;
        int highlight = -1;
        juce::Rectangle<int> listArea;
    };

    // ARTIST: vocal EQ starting points in the style of underground rap artists. Click a card to apply.
    class ArtistPanel : public FloatingPanel
    {
    public:
        explicit ArtistPanel (UhudshaizerAudioProcessor&);
        void resized() override;
        void paint (juce::Graphics&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;

        void applyPreset (int index);
        int getApplied() const noexcept { return applied; }

    private:
        juce::Rectangle<int> cardBounds (int index) const;
        UhudshaizerAudioProcessor& processor;
        juce::TextButton undoButton;
        int hover = -1, applied = -1;
        juce::String status;
    };

    class HelpOverlay : public juce::Component
    {
    public:
        HelpOverlay();
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { setVisible (false); }
    };
}
