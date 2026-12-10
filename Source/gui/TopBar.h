#pragma once

#include "LookAndFeel.h"

namespace uhud::gui
{
    // The big «МОРГНУТЬ СО ВСЕЙ СИЛЫ» button.
    class RageButton : public juce::Button, private juce::Timer
    {
    public:
        RageButton();
        void paintButton (juce::Graphics&, bool over, bool down) override;
        void setActive (bool a);

    private:
        void timerCallback() override;
        bool active = false;
        float pulse = 0.0f;
        int idleTick = 0;
    };

    // Eye-catching ARTIST button: microphone icon + label, opens the artist presets.
    class ArtistButton : public juce::Button
    {
    public:
        ArtistButton() : juce::Button ("Artist") { setTooltip ("Artist presets: vocal EQ in the style of Nettspend, Lildrughill, Protect..."); }
        void paintButton (juce::Graphics&, bool over, bool down) override;
        static juce::Path micIcon (juce::Rectangle<float> r);
    };

    class TopBar : public juce::Component
    {
    public:
        TopBar();
        void paint (juce::Graphics&) override;
        void resized() override;

        void setPresetName (const juce::String& n) { presetButton.setButtonText (n); }
        void setABState (bool isB) { abButton.setButtonText (isB ? "B / A" : "A / B"); abButton.setToggleState (isB, juce::dontSendNotification); }
        void setRageActive (bool a) { rageButton.setActive (a); }
        void setUndoRedoEnabled (bool undo, bool redo) { undoButton.setEnabled (undo); redoButton.setEnabled (redo); }
        void setFullscreen (bool f) { fullscreenButton.setToggleState (f, juce::dontSendNotification); }

        std::function<void()> onUndo, onRedo, onAB, onCopy, onPrev, onNext, onPresetMenu, onHelp, onSettings, onFullscreen, onRage, onArtist;
        void setArtistOpen (bool open) { artistButton.setToggleState (open, juce::dontSendNotification); }

        juce::Component& getPresetButton() { return presetButton; }
        juce::Component& getSettingsButton() { return settingsButton; }

    private:
        IconButton undoButton { "Undo", IconButton::Icon::Undo }, redoButton { "Redo", IconButton::Icon::Redo };
        juce::TextButton abButton { "A / B" }, copyButton { "Copy" };
        IconButton prevButton { "Previous preset", IconButton::Icon::Prev }, nextButton { "Next preset", IconButton::Icon::Next };
        juce::TextButton presetButton { "Default Setting" };
        juce::TextButton helpButton { "Help" };
        IconButton settingsButton { "Settings", IconButton::Icon::Gear };
        IconButton fullscreenButton { "Fullscreen", IconButton::Icon::Fullscreen };
        RageButton rageButton;
        ArtistButton artistButton;
        juce::Rectangle<int> logoArea;
    };
}
