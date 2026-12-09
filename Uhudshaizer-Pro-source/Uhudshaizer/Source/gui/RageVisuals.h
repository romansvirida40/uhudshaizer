#pragma once

#include "LookAndFeel.h"

namespace uhud::gui
{
    // Renders the Rage Mode photo layer and the glitch overlay. Pure GUI: owned by the editor,
    // driven by its timer, never touches the audio thread. Images are decoded once at start-up.
    class RageRenderer
    {
    public:
        RageRenderer();

        void setState (bool active, int level);
        void tick (double dtSeconds);

        bool isVisible() const noexcept { return visibility > 0.001f; }
        float getVisibility() const noexcept { return visibility; }
        float getBurst() const noexcept { return burst; }
        int getLevel() const noexcept { return level; }
        bool isActive() const noexcept { return active; }

        // Photo with pixelation / RGB split / slice displacement, fitted into area.
        void paintPhoto (juce::Graphics&, juce::Rectangle<float> area);
        // The meme caption (bottom part of the photo), crisp, drawn ON TOP of curves and glitches
        // so the text is always fully readable. Uses the area of the last paintPhoto call.
        void paintCaption (juce::Graphics&);
        static constexpr float kCaptionTop = 0.74f;   // caption = bottom 26 % of each picture
        // Noise, scanlines, tears and red flashes over the given area. strength scales everything.
        void paintOverlay (juce::Graphics&, juce::Rectangle<float> area, float strength);

        juce::Rectangle<float> getPhotoBounds (juce::Rectangle<float> area, int forLevel) const;
        const juce::Image& getPhoto (int lvl) const { return photos[juce::jlimit (0, 2, lvl)]; }

        struct LevelLook { float pixel, rgb; int slices, noise; float flash, tears; };
        static LevelLook lookForLevel (int lvl) noexcept;

    private:
        juce::Image makeEffectImage (int lvl, juce::Rectangle<int> size, float pixel, float rgbShift);
        void drawLevel (juce::Graphics&, juce::Rectangle<float> area, int lvl, float alpha);

        juce::Image photos[3];
        juce::Rectangle<float> lastPhotoArea;
        bool active = false;
        int level = 0, previousLevel = 0;
        float visibility = 0.0f;      // 0..1 overall
        float burst = 0.0f;           // transition intensity, decays
        float levelBlend = 1.0f;      // 0 -> previousLevel, 1 -> level
        float flash = 0.0f;
        double time = 0.0;
        juce::Random rng;
        uint32_t frameSeed = 1;
    };

    // Three-position rage level selector + mix / output controls.
    class RageBar : public juce::Component
    {
    public:
        RageBar (juce::AudioProcessorValueTreeState& state);
        ~RageBar() override;
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        int positionToLevel (float x) const;
        float levelToX (float level) const;
        juce::Rectangle<float> trackArea() const;

        juce::AudioProcessorValueTreeState& apvts;
        std::unique_ptr<juce::ParameterAttachment> levelAttachment;
        float levelValue = 0.0f;       // displayed (animated) position
        int currentLevel = 0;
        bool dragging = false;
        float dragX = 0.0f;

        juce::Slider mixKnob, outKnob;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAttachment, outAttachment;
        juce::VBlankAttachment vblank;
    };
}
