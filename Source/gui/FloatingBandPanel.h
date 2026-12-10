#pragma once

#include "LookAndFeel.h"
#include "../PluginProcessor.h"

namespace uhud::gui
{
    // A value you drag, scroll or type: "198.19 Hz", "-2.91 dB", "Q: 1.213".
    class ValueLabel : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
    {
    public:
        enum class Kind { Freq, Gain, Slope, Q };
        ValueLabel();
        void bind (UhudshaizerAudioProcessor&, int band, Kind kind);
        void unbind();
        Kind getKind() const noexcept { return kind; }

        void paint (juce::Graphics&) override;
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

        juce::String text() const;
        std::function<void()> onUserTyped;
        juce::Colour accent { Theme::purpleHi };

    private:
        void timerCallback() override;
        void setNormalised (float v);
        float defaultValue() const;

        juce::RangedAudioParameter* param = nullptr;
        Kind kind = Kind::Freq;
        float dragStart = 0.0f;
        bool dragging = false;
        juce::String shown;
        std::unique_ptr<juce::TextEditor> editor;
    };

    // Small icon of a filter shape (bell, shelves, cuts, notch, band pass, tilt, all pass).
    juce::Path makeShapeIcon (FilterType type, juce::Rectangle<float> r);

    // Compact editor that floats next to the selected node:
    //   [power]  198.19 Hz   [solo] [x]
    //   [shape]  -2.91 dB    [DYN]  [v]
    //            Q: 1.213
    // The shape button opens a row with every filter shape; the arrow opens stereo / content / slope / SC.
    class FloatingBandPanel : public juce::Component, public juce::SettableTooltipClient,
                              private juce::AudioProcessorValueTreeState::Listener
    {
    public:
        explicit FloatingBandPanel (UhudshaizerAudioProcessor&);
        ~FloatingBandPanel() override;

        void setBand (int band);
        int getBand() const noexcept { return band; }
        void setGroupSize (int n) { if (n != groupSize) { groupSize = n; repaint(); } }

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;

        int idealWidth() const noexcept;
        int idealHeight() const noexcept;
        void showShapes (bool show);
        void showMore (bool show);
        bool isShowingShapes() const noexcept { return shapesOpen; }
        // the panel sits above its node: extra rows open upwards so they never cover the node
        void setGrowUp (bool up) { if (up != growUp) { growUp = up; resized(); repaint(); } }
        bool isGrowingUp() const noexcept { return growUp; }

        std::function<void()> onDelete;
        std::function<void()> onUserTyped;

        static constexpr int kMainWidth = 236, kMainHeight = 72;

    private:
        void parameterChanged (const juce::String&, float) override;
        void updateEnablement();
        void setType (FilterType t);
        int mainY() const noexcept { return growUp ? idealHeight() - kMainHeight : 0; }
        juce::Rectangle<int> mainBox() const { return { 0, mainY(), kMainWidth, kMainHeight }; }
        juce::Rectangle<int> shapeRow() const;
        juce::Rectangle<int> shapeCell (int i) const;
        juce::Rectangle<int> moreRow() const;
        juce::Rectangle<int> powerRect() const { return juce::Rectangle<int> (8, 8, 26, 26).translated (0, mainY()); }
        juce::Rectangle<int> shapeRect() const { return juce::Rectangle<int> (8, 38, 26, 26).translated (0, mainY()); }
        juce::Rectangle<int> soloRect() const { return juce::Rectangle<int> (kMainWidth - 62, 8, 26, 24).translated (0, mainY()); }
        juce::Rectangle<int> closeRect() const { return juce::Rectangle<int> (kMainWidth - 32, 8, 24, 24).translated (0, mainY()); }
        juce::Rectangle<int> dynRect() const { return juce::Rectangle<int> (kMainWidth - 64, 40, 30, 22).translated (0, mainY()); }
        juce::Rectangle<int> moreRect() const { return juce::Rectangle<int> (kMainWidth - 32, 40, 24, 22).translated (0, mainY()); }
        BandParams current() const;

        using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
        using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
        using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

        UhudshaizerAudioProcessor& processor;
        int band = -1, groupSize = 1, hoverShape = -1;
        juce::String hoverItem;
        bool shapesOpen = false, moreOpen = false, growUp = false;

        ValueLabel freqLabel, gainLabel, qLabel;

        // extra options (arrow)
        juce::ComboBox stereoBox, contentBox;
        juce::Slider slope;
        juce::TextButton scButton { "SC" };
        std::unique_ptr<ComboAtt> stereoAtt, contentAtt;
        std::unique_ptr<SliderAtt> slopeAtt;
        std::unique_ptr<ButtonAtt> scAtt;
    };
}
