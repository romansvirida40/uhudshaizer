#pragma once

#include "PluginProcessor.h"
#include "gui/LookAndFeel.h"
#include "gui/TopBar.h"
#include "gui/EQGraph.h"
#include "gui/BandPanel.h"
#include "gui/BottomBar.h"
#include "gui/RageVisuals.h"
#include "gui/SidePanels.h"

class UhudshaizerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                        private juce::Timer
{
public:
    static constexpr int kBaseWidth = 1280, kBaseHeight = 780;

    explicit UhudshaizerAudioProcessorEditor (UhudshaizerAudioProcessor&);
    ~UhudshaizerAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    // exposed for the test host
    uhud::gui::EQGraph& getGraph() noexcept { return graph; }
    uhud::gui::RageRenderer& getRageRenderer() noexcept { return rageRenderer; }
    void advanceAnimation (double seconds);

private:
    class GlitchOverlay : public juce::Component
    {
    public:
        explicit GlitchOverlay (uhud::gui::RageRenderer& r) : renderer (r) { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override { renderer.paintOverlay (g, getLocalBounds().toFloat(), renderer.getBurst() * 0.7f); }
    private:
        uhud::gui::RageRenderer& renderer;
    };

    class MainView : public juce::Component
    {
    public:
        void paint (juce::Graphics& g) override;
    };

    void timerCallback() override;
    void layoutMain();
    void showPresetMenu();
    void showSettingsMenu();
    void savePresetDialog();
    void toggleFullscreen();
    void setUiScale (float s);
    void syncFromProcessor();

    UhudshaizerAudioProcessor& processor;
    uhud::gui::UhudLookAndFeel lnf;
    uhud::gui::RageRenderer rageRenderer;
    juce::TooltipWindow tooltips { this, 600 };

    MainView main;
    uhud::gui::TopBar topBar;
    uhud::gui::EQGraph graph;
    uhud::gui::BandPanel bandPanel;
    uhud::gui::BottomBar bottomBar;
    uhud::gui::RageBar rageBar;
    uhud::gui::MatchPanel matchPanel;
    uhud::gui::InstancePanel instancePanel;
    uhud::gui::HelpOverlay help;
    GlitchOverlay glitch { rageRenderer };

    double lastFrameTime = 0.0;
    bool fullscreen = false;
    juce::Rectangle<int> sizeBeforeFullscreen;
    bool lastRage = false;
    int lastLevel = -1;
    juce::Point<int> shake;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UhudshaizerAudioProcessorEditor)
};
