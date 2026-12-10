#pragma once

#include <JuceHeader.h>

#define UTF8(text) juce::String (juce::CharPointer_UTF8 (text))

namespace uhud::gui
{
    namespace Theme
    {
        const juce::Colour bg0       { 0xff07060c };
        const juce::Colour bg1       { 0xff0c0a14 };
        const juce::Colour panel     { 0xff12101c };
        const juce::Colour panelHi   { 0xff1a1728 };
        const juce::Colour border    { 0xff2a2442 };
        const juce::Colour grid      { 0xff1d1a2b };
        const juce::Colour purple    { 0xffa259ff };
        const juce::Colour purpleHi  { 0xffd08cff };
        const juce::Colour purpleDim { 0xff5a3a92 };
        const juce::Colour text      { 0xffe9e5f2 };
        const juce::Colour textDim   { 0xff8d86a3 };
        const juce::Colour red       { 0xffff2a4d };
        const juce::Colour redHi     { 0xffff6b81 };
        const juce::Colour green     { 0xff47f08a };

        juce::Colour bandColour (int band);
        juce::Font font (float height, bool bold = false);
    }

    class UhudLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        UhudLookAndFeel();

        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                               float startAngle, float endAngle, juce::Slider&) override;
        void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                               juce::Slider::SliderStyle, juce::Slider&) override;
        juce::Label* createSliderTextBox (juce::Slider&) override;

        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
        void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

        void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override;
        void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

        void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
        void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                                bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                                const juce::String& shortcut, const juce::Drawable* icon, const juce::Colour* textColour) override;
        juce::Font getPopupMenuFont() override;

        void drawTooltip (juce::Graphics&, const juce::String& text, int w, int h) override;
        juce::Font getLabelFont (juce::Label&) override;
        void drawLabel (juce::Graphics&, juce::Label&) override;
    };

    // A flat icon button drawing a path.
    class IconButton : public juce::Button
    {
    public:
        enum class Icon { Undo, Redo, Prev, Next, Gear, Fullscreen, Help, Close, Bolt, Link, Trash, Power, Folder };
        IconButton (const juce::String& name, Icon icon);
        void paintButton (juce::Graphics&, bool over, bool down) override;
        static juce::Path makeIcon (Icon icon, juce::Rectangle<float> r);

    private:
        Icon icon;
    };
}
