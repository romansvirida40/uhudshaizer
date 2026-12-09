#include "RageVisuals.h"
#include "../Parameters.h"
#include "BinaryData.h"

namespace uhud::gui
{
    RageRenderer::RageRenderer()
    {
        const struct { const char* data; int size; } sources[] {
            { BinaryData::rage_level1_jpg, BinaryData::rage_level1_jpgSize },
            { BinaryData::rage_level2_jpg, BinaryData::rage_level2_jpgSize },
            { BinaryData::rage_level3_jpg, BinaryData::rage_level3_jpgSize } };

        for (int i = 0; i < 3; ++i)
        {
            auto img = juce::ImageCache::getFromMemory (sources[i].data, sources[i].size);
            photos[i] = img.isValid() ? img.convertedToFormat (juce::Image::ARGB) : juce::Image();
        }
    }

    RageRenderer::LevelLook RageRenderer::lookForLevel (int lvl) noexcept
    {
        switch (juce::jlimit (0, 2, lvl))
        {
            //               pixel  rgb   slices noise flash  tears
            case 0:  return { 1.4f, 1.0f, 1,  10,   0.00f, 0.0f };   // СЛАБО: practically clean
            case 1:  return { 2.6f, 3.5f, 3,  45,   0.10f, 0.3f };   // СРЕДНЕ: pixel + RGB split
            default: return { 4.0f, 6.0f, 7,  140,  0.40f, 1.0f };   // СО ВСЕЙ СИЛЫ: everything, face still recognisable
        }
    }

    void RageRenderer::setState (bool shouldBeActive, int newLevel)
    {
        newLevel = juce::jlimit (0, 2, newLevel);
        if (shouldBeActive && ! active)
        {
            burst = 1.0f;            // activation animation
            flash = 1.0f;
            previousLevel = level = newLevel;
            levelBlend = 1.0f;
        }
        else if (! shouldBeActive && active)
        {
            burst = juce::jmax (burst, 0.6f);  // short glitch while disappearing
        }
        else if (shouldBeActive && newLevel != level)
        {
            previousLevel = level;
            level = newLevel;
            levelBlend = 0.0f;
            burst = juce::jmax (burst, 0.75f);
            flash = juce::jmax (flash, newLevel == 2 ? 1.0f : 0.5f);
        }
        active = shouldBeActive;
    }

    void RageRenderer::tick (double dt)
    {
        time += dt;
        const float fd = (float) dt;
        if (active) visibility = juce::jmin (1.0f, visibility + fd * 4.0f);
        else        visibility = juce::jmax (0.0f, visibility - fd * 3.0f);
        burst = juce::jmax (0.0f, burst - fd * 1.6f);
        levelBlend = juce::jmin (1.0f, levelBlend + fd * 2.4f);
        flash = juce::jmax (0.0f, flash - fd * 3.0f);

        // random flashes in the strongest level
        if (active && rng.nextFloat() < lookForLevel (level).flash * fd * 6.0f)
            flash = juce::jmax (flash, 0.4f + 0.6f * rng.nextFloat());

        frameSeed = (uint32_t) rng.nextInt();
    }

    juce::Rectangle<float> RageRenderer::getPhotoBounds (juce::Rectangle<float> area, int forLevel) const
    {
        const auto& img = getPhoto (forLevel);
        if (! img.isValid()) return area.reduced (area.getWidth() * 0.2f, 10.0f);
        const float h = area.getHeight() * 0.92f;
        const float w = h * (float) img.getWidth() / (float) img.getHeight();
        auto r = juce::Rectangle<float> (w, h).withCentre (area.getCentre());
        if (r.getWidth() > area.getWidth() * 0.9f)
            r = r.withSizeKeepingCentre (area.getWidth() * 0.9f, area.getWidth() * 0.9f * (float) img.getHeight() / (float) img.getWidth());
        return r;
    }

    juce::Image RageRenderer::makeEffectImage (int lvl, juce::Rectangle<int> size, float pixel, float rgbShift)
    {
        using namespace juce;
        const auto& src = getPhoto (lvl);
        if (! src.isValid() || size.isEmpty()) return {};

        const int block = jmax (1, roundToInt (pixel));
        const int sw = jmax (8, size.getWidth() / block), sh = jmax (8, size.getHeight() / block);
        auto small = src.rescaled (sw, sh, Graphics::mediumResamplingQuality).convertedToFormat (Image::ARGB);

        const int shift = rgbShift > 0.5f ? jmax (1, roundToInt (rgbShift / (float) block)) : 0;
        if (shift == 0) return small;

        Image out (Image::ARGB, sw, sh, false);
        const Image::BitmapData in (small, Image::BitmapData::readOnly);
        Image::BitmapData dst (out, Image::BitmapData::writeOnly);
        for (int y = 0; y < sh; ++y)
        {
            const int ys = jlimit (0, sh - 1, y + (shift > 2 ? (y % 7 == 0 ? 1 : 0) : 0));
            for (int x = 0; x < sw; ++x)
            {
                const auto cr = in.getPixelColour (jlimit (0, sw - 1, x + shift), ys);
                const auto cg = in.getPixelColour (x, y);
                const auto cb = in.getPixelColour (jlimit (0, sw - 1, x - shift), y);
                dst.setPixelColour (x, y, Colour (cr.getRed(), cg.getGreen(), cb.getBlue()));
            }
        }
        return out;
    }

    void RageRenderer::drawLevel (juce::Graphics& g, juce::Rectangle<float> area, int lvl, float alpha)
    {
        using namespace juce;
        if (alpha <= 0.001f) return;
        const auto look = lookForLevel (lvl);
        const float boost = 1.0f + 2.2f * burst;
        auto dest = getPhotoBounds (area, lvl);

        // jitter
        Random r ((int64) frameSeed);
        const float jitter = (lvl == 0 ? 0.0f : (float) lvl * 1.5f) * boost;
        dest = dest.translated ((r.nextFloat() - 0.5f) * jitter, (r.nextFloat() - 0.5f) * jitter * 0.5f);

        const float pixel = juce::jmin (12.0f, look.pixel * (1.0f + 1.2f * burst));
        const float rgb = look.rgb * boost;
        auto img = makeEffectImage (lvl, dest.toNearestInt(), pixel, rgb);
        if (! img.isValid()) return;

        g.saveState();
        g.setOpacity (alpha);
        g.setImageResamplingQuality (pixel > 1.5f ? Graphics::lowResamplingQuality : Graphics::highResamplingQuality);
        g.drawImage (img, dest, RectanglePlacement::stretchToFit);

        // displaced slices
        const int slices = (int) ((float) look.slices * boost);
        for (int i = 0; i < slices; ++i)
        {
            const float sh = 2.0f + r.nextFloat() * (6.0f + 18.0f * (float) lvl);
            const float sy = dest.getY() + r.nextFloat() * (dest.getHeight() * kCaptionTop - sh);
            const float dx = (r.nextFloat() - 0.5f) * (8.0f + 30.0f * (float) lvl) * boost;
            g.saveState();
            g.reduceClipRegion (Rectangle<float> (dest.getX() - 60.0f, sy, dest.getWidth() + 120.0f, sh).toNearestInt());
            g.drawImage (img, dest.translated (dx, 0.0f), RectanglePlacement::stretchToFit);
            g.restoreState();
        }

        // frame glow
        g.setColour ((lvl == 2 ? Theme::red : Theme::purple).withAlpha (0.5f * alpha));
        g.drawRect (dest.expanded (2.0f), 2.0f);
        g.restoreState();
    }

    void RageRenderer::paintCaption (juce::Graphics& g)
    {
        using namespace juce;
        if (! isVisible() || lastPhotoArea.isEmpty()) return;

        auto drawOne = [&] (int lvl, float alpha)
        {
            const auto& img = getPhoto (lvl);
            if (! img.isValid() || alpha <= 0.001f) return;
            const auto dest = getPhotoBounds (lastPhotoArea, lvl);
            const int sy = roundToInt ((float) img.getHeight() * kCaptionTop);
            const int sh = img.getHeight() - sy;
            const auto capDest = Rectangle<float>::leftTopRightBottom (dest.getX(), dest.getY() + dest.getHeight() * kCaptionTop,
                                                                       dest.getRight(), dest.getBottom());
            g.saveState();
            g.setImageResamplingQuality (Graphics::highResamplingQuality);

            // light chromatic ghost for the glitch feel (does not hurt legibility)
            if (lvl > 0)
            {
                const float off = 1.5f + (float) lvl + 3.0f * burst;
                g.setOpacity (alpha * 0.30f);
                g.drawImage (img, capDest.translated (-off, 0.0f).toNearestInt().getX(), capDest.toNearestInt().getY(),
                             capDest.toNearestInt().getWidth(), capDest.toNearestInt().getHeight(), 0, sy, img.getWidth(), sh);
            }
            g.setOpacity (alpha);
            const auto d = capDest.toNearestInt();
            g.drawImage (img, d.getX(), d.getY(), d.getWidth(), d.getHeight(), 0, sy, img.getWidth(), sh);
            g.restoreState();
        };

        if (levelBlend < 1.0f && previousLevel != level)
            drawOne (previousLevel, visibility * (1.0f - levelBlend));
        drawOne (level, visibility * (levelBlend < 1.0f ? jmax (0.15f, levelBlend) : 1.0f));
    }

    void RageRenderer::paintPhoto (juce::Graphics& g, juce::Rectangle<float> area)
    {
        lastPhotoArea = area;
        if (! isVisible()) return;

        // dark veil so the photo reads over the spectrum
        g.setColour (juce::Colours::black.withAlpha (0.35f * visibility));
        g.fillRect (area);

        if (levelBlend < 1.0f && previousLevel != level)
            drawLevel (g, area, previousLevel, visibility * (1.0f - levelBlend));
        drawLevel (g, area, level, visibility * (levelBlend < 1.0f ? juce::jmax (0.15f, levelBlend) : 1.0f));
    }

    void RageRenderer::paintOverlay (juce::Graphics& g, juce::Rectangle<float> area, float strength)
    {
        using namespace juce;
        const float s = strength * juce::jmax (visibility, burst);
        if (s <= 0.001f) return;

        const auto look = lookForLevel (level);
        const float boost = 1.0f + 2.5f * burst;
        Random r ((int64) frameSeed ^ 0x5a5a5a5a);

        // scanlines
        g.setColour (Colours::black.withAlpha (0.10f * s * (0.5f + 0.5f * (float) level)));
        for (float y = area.getY(); y < area.getBottom(); y += 3.0f)
            g.fillRect (area.getX(), y, area.getWidth(), 1.0f);

        // digital noise blocks
        const int noise = (int) ((float) look.noise * boost * s);
        const Colour noiseCols[] { Colours::white, Theme::purpleHi, Theme::red, Colour (0xff2fe0ea), Colours::black };
        for (int i = 0; i < noise; ++i)
        {
            const float w = 2.0f + r.nextFloat() * (level == 2 ? 60.0f : 18.0f);
            const float h = 1.0f + r.nextFloat() * (level == 2 ? 6.0f : 3.0f);
            const float x = area.getX() + r.nextFloat() * area.getWidth();
            const float y = area.getY() + r.nextFloat() * area.getHeight();
            g.setColour (noiseCols[r.nextInt (5)].withAlpha ((0.15f + 0.5f * r.nextFloat()) * s));
            g.fillRect (x, y, w, h);
        }

        // horizontal tears
        const int tears = (int) (look.tears * 4.0f * boost);
        for (int i = 0; i < tears; ++i)
        {
            if (r.nextFloat() > 0.5f) continue;
            const float y = area.getY() + r.nextFloat() * area.getHeight();
            g.setColour (Colours::black.withAlpha (0.7f * s));
            g.fillRect (area.getX(), y, area.getWidth(), 1.0f + r.nextFloat() * 4.0f);
            g.setColour (Theme::red.withAlpha (0.5f * s));
            g.fillRect (area.getX() + r.nextFloat() * area.getWidth() * 0.5f, y + 2.0f, area.getWidth() * 0.5f * r.nextFloat(), 1.0f);
        }

        // red flash
        const float f = flash * (level == 0 ? 0.25f : (level == 1 ? 0.5f : 1.0f));
        if (f > 0.01f)
        {
            ColourGradient grad (Theme::red.withAlpha (0.45f * f * strength), area.getCentreX(), area.getCentreY(),
                                 Theme::red.withAlpha (0.12f * f * strength), area.getX(), area.getY(), true);
            g.setGradientFill (grad);
            g.fillRect (area);
        }

        // vignette
        if (visibility > 0.0f && strength >= 1.0f)
        {
            ColourGradient v (Colours::transparentBlack, area.getCentreX(), area.getCentreY(),
                              Colours::black.withAlpha (0.45f * visibility), area.getX(), area.getY(), true);
            g.setGradientFill (v);
            g.fillRect (area);
        }
    }

    // ============================================================================================
    RageBar::RageBar (juce::AudioProcessorValueTreeState& state)
        : apvts (state),
          vblank (this, [this]
          {
              const float target = dragging ? (float) positionToLevel (dragX) : (float) currentLevel;
              const float prev = levelValue;
              levelValue += (target - levelValue) * 0.3f;
              if (std::abs (levelValue - prev) > 0.0005f) repaint();
          })
    {
        auto* p = apvts.getParameter (ID::rageLevel);
        levelAttachment = std::make_unique<juce::ParameterAttachment> (*p, [this] (float v)
        {
            currentLevel = juce::jlimit (0, 2, juce::roundToInt (v));
            if (! isShowing()) levelValue = (float) currentLevel;
            repaint();
        }, apvts.undoManager);
        levelAttachment->sendInitialUpdate();
        levelValue = (float) currentLevel;

        for (auto* k : { &mixKnob, &outKnob })
        {
            k->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            k->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 15);
            k->setColour (juce::Slider::rotarySliderFillColourId, Theme::red);
            addAndMakeVisible (k);
        }
        mixKnob.setTooltip ("Rage mix (dry/wet)");
        outKnob.setTooltip ("Rage output gain");
        mixAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, ID::rageMix, mixKnob);
        outAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, ID::rageOutput, outKnob);
    }

    RageBar::~RageBar() = default;

    juce::Rectangle<float> RageBar::trackArea() const
    {
        auto r = getLocalBounds().toFloat();
        r.removeFromLeft (110.0f);
        r.removeFromRight (150.0f);
        return r.reduced (40.0f, 0.0f).withTrimmedTop (10.0f).withHeight (22.0f);
    }

    float RageBar::levelToX (float lvl) const
    {
        const auto t = trackArea();
        return t.getX() + t.getWidth() * lvl * 0.5f;
    }

    int RageBar::positionToLevel (float x) const
    {
        const auto t = trackArea();
        return juce::jlimit (0, 2, juce::roundToInt ((x - t.getX()) / t.getWidth() * 2.0f));
    }

    void RageBar::mouseDown (const juce::MouseEvent& e)
    {
        dragging = true;
        dragX = e.position.x;
        levelAttachment->beginGesture();
    }

    void RageBar::mouseDrag (const juce::MouseEvent& e)
    {
        dragX = e.position.x;
        const int l = positionToLevel (dragX);
        if (l != currentLevel)
            levelAttachment->setValueAsPartOfGesture ((float) l);
    }

    void RageBar::mouseUp (const juce::MouseEvent& e)
    {
        dragX = e.position.x;
        const int l = positionToLevel (dragX);
        levelAttachment->setValueAsPartOfGesture ((float) l);
        levelAttachment->endGesture();
        dragging = false;
    }

    void RageBar::paint (juce::Graphics& g)
    {
        using namespace juce;
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (Colour (0xf0100509));
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (Theme::red.withAlpha (0.8f));
        g.drawRoundedRectangle (r, 12.0f, 1.5f);

        auto title = r.withWidth (110.0f).reduced (14.0f, 6.0f);
        g.setColour (Theme::redHi);
        g.setFont (Theme::font (15.0f, true));
        g.drawFittedText ("RAGE\nMODE", title.toNearestInt(), Justification::centredLeft, 2);

        const auto t = trackArea();
        const float cy = t.getCentreY();

        // track
        g.setColour (Theme::border);
        g.fillRoundedRectangle (t.getX(), cy - 3.0f, t.getWidth(), 6.0f, 3.0f);
        ColourGradient fill (Colour (0xffff9a3d), t.getX(), cy, Theme::red, t.getRight(), cy, false);
        g.setGradientFill (fill);
        const float thumbX = levelToX (levelValue);
        g.fillRoundedRectangle (t.getX(), cy - 3.0f, thumbX - t.getX(), 6.0f, 3.0f);

        const auto& names = rageLevelNames();
        for (int i = 0; i < 3; ++i)
        {
            const float x = levelToX ((float) i);
            const bool on = i == currentLevel;
            g.setColour (on ? Colours::white : Theme::textDim);
            g.fillEllipse (x - 5.0f, cy - 5.0f, 10.0f, 10.0f);
            g.setFont (Theme::font (13.0f, on));
            g.setColour (on ? Theme::redHi : Theme::textDim);
            g.drawText (names[i], Rectangle<float> (x - 70.0f, cy + 9.0f, 140.0f, 18.0f), Justification::centred);
        }

        // thumb
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (Theme::red.withAlpha (0.15f * (float) i));
            const float rr = 9.0f + (float) (4 - i) * 3.0f;
            g.fillEllipse (thumbX - rr, cy - rr, rr * 2.0f, rr * 2.0f);
        }
        g.setColour (Colours::white);
        g.fillEllipse (thumbX - 8.0f, cy - 8.0f, 16.0f, 16.0f);
        g.setColour (Theme::red);
        g.fillEllipse (thumbX - 4.0f, cy - 4.0f, 8.0f, 8.0f);

        // knob labels
        g.setFont (Theme::font (11.0f));
        g.setColour (Theme::textDim);
        g.drawText ("MIX", mixKnob.getBounds().toFloat().withHeight (12.0f).translated (0, -11.0f), Justification::centred);
        g.drawText ("OUT", outKnob.getBounds().toFloat().withHeight (12.0f).translated (0, -11.0f), Justification::centred);
    }

    void RageBar::resized()
    {
        auto r = getLocalBounds().reduced (8, 4);
        auto knobs = r.removeFromRight (140);
        knobs.removeFromTop (9);
        mixKnob.setBounds (knobs.removeFromLeft (70));
        outKnob.setBounds (knobs);
    }
}
