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

        void setState (bool active, float amountPercent);
        // Bass energy of the output (dB); strong hits shake the UI and crack the "glass" in Rage Mode.
        void setBassLevel (float db);
        float getAmount() const noexcept { return amount; }
        float takeShake() noexcept { const float s = shake; return s; }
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

        // Cracked glass in the corners of the plugin window (level "СО ВСЕЙ СИЛЫ"), away from the photo.
        void paintCornerCracks (juce::Graphics&, juce::Rectangle<float> windowArea);
        float getCrackAmount() const noexcept { return crackAmount; }

        juce::Rectangle<float> getPhotoBounds (juce::Rectangle<float> area, int forLevel) const;
        const juce::Image& getPhoto (int lvl) const { return photos[juce::jlimit (0, 2, lvl)]; }

        struct LevelLook { float pixel, rgb; int slices, noise; float flash, tears; };
        static LevelLook lookForLevel (int lvl) noexcept;
        static LevelLook lookForAmount (float amountPercent) noexcept;   // continuous, per zone

    private:
        juce::Image makeEffectImage (int lvl, juce::Rectangle<int> size, float pixel, float rgbShift);
        void drawLevel (juce::Graphics&, juce::Rectangle<float> area, int lvl, float alpha);

        juce::Image photos[3];
        float amount = 20.0f;
        float bassAvg = -100.0f, shake = 0.0f;
        float crackAmount = 0.0f;           // 0..1, follows the amount above 70 %
        double glitchClock = 0.0;           // the glitch pattern changes ~12x per second (less flicker)
        struct CrackSeg { juce::Point<float> a, b; float width; float dist; };   // dist: 0 at impact .. 1 at the tip
        struct Shard { juce::Path path; float tone; };
        struct Impact { juce::Point<float> centre; float radius; std::vector<CrackSeg> segs; std::vector<Shard> shards; };
        std::vector<Impact> impacts;
        juce::Rectangle<float> crackArea;
        void buildCracks (juce::Rectangle<float> area);

        // render caches (the effects only change in steps, so most frames just copy images)
        struct EffectEntry { int lvl, w, h, block, shift; juce::Image img; juce::uint32 used; };
        std::vector<EffectEntry> effectCache;
        struct ScaledEntry { int lvl, w, h; juce::Image img; };
        std::vector<ScaledEntry> scaledCache, captionCache;
        juce::uint32 cacheClock = 0;
        const juce::Image& scaledPhoto (int lvl, int w, int h);
        const juce::Image& scaledCaption (int lvl, int w, int h);
        struct CrackLayer { juce::Image img; juce::Rectangle<int> bounds; };
        std::vector<CrackLayer> crackLayers;
        float crackLayerAmount = -1.0f;
        void rebuildCrackLayers();
        void paintImpact (juce::Graphics&, size_t index);
        juce::Image vignette;
        juce::Rectangle<float> vignetteArea;

        // glitch activity: strong right after switching on / changing zone, then calm with rare short flare-ups
        float glitchEnv = 0.0f;
        float nextSpikeIn = 3.0f;
        float glitchIntensity() const noexcept { return 0.12f + 0.88f * juce::jmax (glitchEnv, burst); }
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

    // Rage amount slider 0..100 % (zones СЛАБО / СРЕДНЕ / СО ВСЕЙ СИЛЫ), random mode, mix / output.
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
        void mouseDoubleClick (const juce::MouseEvent&) override;

        // effective amount (differs from the parameter in random mode)
        void setDisplayedAmount (float a);

    private:
        float xToAmount (float x) const;
        float amountToX (float a) const;
        juce::Rectangle<float> trackArea() const;

        juce::AudioProcessorValueTreeState& apvts;
        std::unique_ptr<juce::ParameterAttachment> amountAttachment;
        float paramAmount = 20.0f, shownAmount = 20.0f;
        bool dragging = false;

        juce::Slider mixKnob, outKnob;
        juce::TextButton randomButton { "RANDOM" };
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAttachment, outAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> randomAttachment;
    };
}
