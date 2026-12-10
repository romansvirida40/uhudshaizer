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
                                        private juce::Timer,
                                        private juce::AudioProcessorValueTreeState::Listener
{
public:
    static constexpr int kBaseWidth = 1280, kBaseHeight = 780;
    uhud::gui::AssistPanel& getAssistPanel() noexcept { return assistPanel; }
    uhud::gui::DetectPanel& getDetectPanel() noexcept { return detectPanel; }
    uhud::gui::ArtistPanel& getArtistPanel() noexcept { return artistPanel; }
    uhud::gui::TopBar& getTopBar() noexcept { return topBar; }
    uhud::gui::EQGraph& getGraph() noexcept { return graph; }

    explicit UhudshaizerAudioProcessorEditor (UhudshaizerAudioProcessor&);
    ~UhudshaizerAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    // exposed for the test host
    uhud::gui::RageRenderer& getRageRenderer() noexcept { return rageRenderer; }
    void advanceAnimation (double seconds);

private:
    class GlitchOverlay : public juce::Component
    {
    public:
        explicit GlitchOverlay (uhud::gui::RageRenderer& r) : renderer (r) { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override
        {
            renderer.paintOverlay (g, getLocalBounds().toFloat(), renderer.getBurst() * 0.5f);
            renderer.paintCornerCracks (g, getLocalBounds().toFloat());   // broken glass at "СО ВСЕЙ СИЛЫ"
        }
    private:
        uhud::gui::RageRenderer& renderer;
    };

    class MainView : public juce::Component
    {
    public:
        MainView() { setOpaque (true); }
        void paint (juce::Graphics& g) override;
    private:
        juce::Image background;
    };

    void timerCallback() override;
    void parameterChanged (const juce::String& id, float value) override;
    void syncLastBandValues();
    void showPanel (juce::Component* panel);
    void showAbout();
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
    uhud::gui::AssistPanel assistPanel;
    uhud::gui::DetectPanel detectPanel;
    uhud::gui::ArtistPanel artistPanel;
    uhud::gui::HelpOverlay help;
    GlitchOverlay glitch { rageRenderer };

    double lastFrameTime = 0.0;
    bool fullscreen = false;
    juce::Rectangle<int> sizeBeforeFullscreen;
    bool lastRage = false, glitchWasActive = false, sizeInitialised = false;
    float lastCrack = 0.0f;
    int lastLevel = -1;
    juce::Point<int> shake;

    // group editing from the knobs + "cut filters default to 24 dB/oct"
    std::array<float, uhud::kNumBands> lastFreq {}, lastGain {}, lastQ {}, lastType {};
    bool linking = false;
    double lastTypedEdit = 0.0;    // a value typed into a panel knob also moves the selected group

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UhudshaizerAudioProcessorEditor)
};
