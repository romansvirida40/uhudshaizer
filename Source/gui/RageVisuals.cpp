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
            case 0:  return { 1.4f, 1.0f, 1,  4,    0.00f, 0.0f };   // СЛАБО: practically clean
            case 1:  return { 2.6f, 3.0f, 2,  14,   0.06f, 0.2f };   // СРЕДНЕ: pixel + RGB split
            default: return { 4.0f, 5.0f, 4,  36,   0.20f, 0.6f };   // СО ВСЕЙ СИЛЫ: strongest, but easy on the eyes
        }
    }

    RageRenderer::LevelLook RageRenderer::lookForAmount (float a) noexcept
    {
        a = juce::jlimit (0.0f, 100.0f, a);
        const LevelLook none { 1.0f, 0.0f, 0, 0, 0.0f, 0.0f };
        const LevelLook anchors[] { none, lookForLevel (0), lookForLevel (1), lookForLevel (2) };
        const float pos[] { 0.0f, 35.0f, 70.0f, 100.0f };
        const int i = rageLevelForAmount (a);
        // inside a zone the look grows from the previous level's look to this level's look
        const float t = (a - pos[i]) / (pos[i + 1] - pos[i]);
        const auto& x = anchors[i];
        const auto& y = anchors[i + 1];
        auto lerp = [t] (float u, float v) { return u + t * (v - u); };
        return { lerp (x.pixel, y.pixel), lerp (x.rgb, y.rgb), juce::roundToInt (lerp ((float) x.slices, (float) y.slices)),
                 juce::roundToInt (lerp ((float) x.noise, (float) y.noise)), lerp (x.flash, y.flash), lerp (x.tears, y.tears) };
    }

    void RageRenderer::setBassLevel (float db)
    {
        if (! active) { bassAvg = db; return; }
        // a hit = bass clearly above its recent average
        const bool hit = db > bassAvg + 6.0f && db > -30.0f;
        bassAvg += (db > bassAvg ? 0.08f : 0.02f) * (db - bassAvg);
        if (! hit) return;

        const float strength = amount / 100.0f;
        shake = juce::jmax (shake, 0.3f + 0.7f * strength);
    }

    void RageRenderer::setState (bool shouldBeActive, float newAmount)
    {
        amount = juce::jlimit (0.0f, 100.0f, newAmount);
        const int newLevel = rageLevelForAmount (amount);
        if (shouldBeActive && ! active)
        {
            glitchEnv = 1.0f;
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
            glitchEnv = 1.0f;        // entering a new zone: a strong flare that then calms down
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
        shake = juce::jmax (0.0f, shake - fd * 4.0f);

        // glitch activity decays; rare random flare-ups (more often the harder the setting)
        glitchEnv *= std::exp (-fd / 0.7f);
        if (active)
        {
            nextSpikeIn -= fd;
            if (nextSpikeIn <= 0.0f)
            {
                glitchEnv = juce::jmax (glitchEnv, 0.35f + 0.45f * rng.nextFloat());
                nextSpikeIn = (2.0f + 5.0f * rng.nextFloat()) * (1.6f - amount / 100.0f);
            }
        }

        // cracks appear above 70 % and grow toward 100 %
        const float crackTarget = active ? juce::jlimit (0.0f, 1.0f, (amount - 70.0f) / 30.0f) : 0.0f;
        crackAmount += (crackTarget - crackAmount) * juce::jmin (1.0f, fd * (crackTarget > crackAmount ? 10.0f : 3.0f));

        // random flashes, more often the harder it hits
        if (active && rng.nextFloat() < lookForAmount (amount).flash * fd * 6.0f)
            flash = juce::jmax (flash, 0.4f + 0.6f * rng.nextFloat());

        // new glitch pattern only every ~80 ms (bursts: faster) -> much less flicker
        glitchClock += dt;
        if (glitchClock >= (burst > 0.2f ? 0.04 : 0.085))
        {
            glitchClock = 0.0;
            frameSeed = (uint32_t) rng.nextInt();
        }
    }

    void RageRenderer::buildCracks (juce::Rectangle<float> area)
    {
        using namespace juce;
        crackArea = area;
        impacts.clear();
        Random cr (1977);   // fixed seed: the same break every time, like a real broken screen

        // two impacts in the corners of the window, away from the photo in the middle
        const Point<float> centres[2] { { area.getRight() - area.getWidth() * 0.085f, area.getY() + area.getHeight() * 0.64f },
                                        { area.getX() + area.getWidth() * 0.045f,  area.getY() + area.getHeight() * 0.12f } };
        const float radii[2] { area.getHeight() * 0.36f, area.getHeight() * 0.22f };

        for (int k = 0; k < 2; ++k)
        {
            Impact im;
            im.centre = centres[k];
            im.radius = radii[k];
            const float R = im.radius;

            // 1) crushed core: many tiny chips around the impact
            for (int i = 0; i < 26; ++i)
            {
                const float ang = cr.nextFloat() * MathConstants<float>::twoPi;
                const float r0 = R * 0.01f * cr.nextFloat(), r1 = R * (0.03f + 0.05f * cr.nextFloat());
                im.segs.push_back ({ im.centre + Point<float> (std::cos (ang), std::sin (ang)) * r0,
                                     im.centre + Point<float> (std::cos (ang + 0.3f), std::sin (ang + 0.3f)) * r1, 0.9f, 0.05f });
            }

            // 2) radial cracks: jagged, tapering, occasionally branching
            const int numRays = k == 0 ? 14 : 10;
            std::vector<std::vector<Point<float>>> rays;
            std::function<void (Point<float>, float, float, float, int)> grow;
            grow = [&] (Point<float> p, float ang, float remaining, float startDist, int depth)
            {
                std::vector<Point<float>> pts { p };
                float travelled = 0.0f;
                while (travelled < remaining)
                {
                    const float step = R * (0.035f + 0.05f * cr.nextFloat());
                    ang += (cr.nextFloat() - 0.5f) * 0.45f;
                    const Point<float> q = p + Point<float> (std::cos (ang), std::sin (ang)) * step;
                    const float d = (startDist + travelled) / R;
                    im.segs.push_back ({ p, q, jmax (0.35f, 2.4f * (1.0f - d)) / (1.0f + (float) depth * 0.6f), d });
                    pts.push_back (q);
                    p = q;
                    travelled += step;
                    if (depth < 2 && cr.nextFloat() < 0.12f)
                        grow (p, ang + (cr.nextBool() ? 1.0f : -1.0f) * (0.35f + 0.4f * cr.nextFloat()),
                              (remaining - travelled) * (0.3f + 0.4f * cr.nextFloat()), startDist + travelled, depth + 1);
                }
                if (depth == 0) rays.push_back (pts);
            };
            for (int i = 0; i < numRays; ++i)
            {
                const float ang = MathConstants<float>::twoPi * ((float) i + 0.7f * cr.nextFloat()) / (float) numRays;
                grow (im.centre, ang, R * (0.45f + 0.55f * cr.nextFloat()), 0.0f, 0);
            }

            // 3) concentric rings: slightly curved links between neighbouring rays
            for (int ring = 1; ring <= 4; ++ring)
            {
                const float target = R * (0.10f + 0.17f * (float) ring) * (0.85f + 0.3f * cr.nextFloat());
                for (int i = 0; i < (int) rays.size(); ++i)
                {
                    if (cr.nextFloat() < 0.3f + 0.1f * (float) ring) continue;
                    const auto& ra = rays[(size_t) i];
                    const auto& rb = rays[(size_t) ((i + 1) % (int) rays.size())];
                    auto pick = [&] (const std::vector<Point<float>>& r) -> Point<float>
                    {
                        for (auto& q : r) if (q.getDistanceFrom (im.centre) >= target) return q;
                        return r.back();
                    };
                    const auto pa = pick (ra), pb = pick (rb);
                    if (pa.getDistanceFrom (im.centre) < target * 0.7f || pb.getDistanceFrom (im.centre) < target * 0.7f) continue;
                    // two segments bowed outward
                    const auto mid = (pa + pb) * 0.5f;
                    const auto bow = mid + (mid - im.centre) * (0.04f + 0.05f * cr.nextFloat());
                    const float d = target / R;
                    const float w = jmax (0.35f, 1.3f * (1.0f - d));
                    im.segs.push_back ({ pa, bow, w, d });
                    im.segs.push_back ({ bow, pb, w, d });
                    if (ring <= 2 && cr.nextFloat() < 0.55f)
                    {
                        Shard sh;
                        sh.path.startNewSubPath (im.centre);
                        sh.path.lineTo (pa);
                        sh.path.lineTo (bow);
                        sh.path.lineTo (pb);
                        sh.path.closeSubPath();
                        sh.tone = cr.nextFloat() * 2.0f - 1.0f;   // lighter or darker pane
                        im.shards.push_back (sh);
                    }
                }
            }
            impacts.push_back (std::move (im));
        }
    }

    void RageRenderer::paintCornerCracks (juce::Graphics& g, juce::Rectangle<float> area)
    {
        if (crackAmount <= 0.01f) return;
        if (area != crackArea || impacts.empty()) { buildCracks (area); crackLayerAmount = -1.0f; }
        // the glass only changes when the amount moves: redraw it in steps of 2 %, copy it otherwise
        const float q = std::round (crackAmount * 50.0f) / 50.0f;
        if (std::abs (q - crackLayerAmount) > 0.001f || crackLayers.size() != impacts.size())
        {
            crackLayerAmount = q;
            rebuildCrackLayers();
        }
        for (auto& l : crackLayers)
            if (l.img.isValid() && g.clipRegionIntersects (l.bounds))
                g.drawImageAt (l.img, l.bounds.getX(), l.bounds.getY());
    }

    void RageRenderer::rebuildCrackLayers()
    {
        using namespace juce;
        crackLayers.clear();
        const float savedAmount = crackAmount;
        crackAmount = crackLayerAmount;
        for (size_t k = 0; k < impacts.size(); ++k)
        {
            const auto& im = impacts[k];
            Rectangle<float> bb (im.centre, im.centre);
            for (auto& sh : im.shards) bb = bb.getUnion (sh.path.getBounds());
            for (auto& sg : im.segs) bb = bb.getUnion (Rectangle<float> (sg.a, sg.b));
            auto bounds = bb.expanded (6.0f).getSmallestIntegerContainer().getIntersection (crackArea.getSmallestIntegerContainer());
            CrackLayer layer;
            layer.bounds = bounds;
            if (! bounds.isEmpty())
            {
                layer.img = Image (Image::ARGB, bounds.getWidth(), bounds.getHeight(), true);
                Graphics g (layer.img);
                g.addTransform (AffineTransform::translation ((float) -bounds.getX(), (float) -bounds.getY()));
                paintImpact (g, k);
            }
            crackLayers.push_back (std::move (layer));
        }
        crackAmount = savedAmount;
    }

    void RageRenderer::paintImpact (juce::Graphics& g, size_t k)
    {
        using namespace juce;
        {
            const auto& im = impacts[k];
            const float a = crackAmount * (k == 0 ? 1.0f : 0.85f);
            const float reach = 0.25f + 0.75f * crackAmount;          // cracks spread as the amount rises

            // panes catch the light differently
            for (auto& sh : im.shards)
            {
                const auto c = sh.tone > 0 ? Colours::white : Colours::black;
                g.setColour (c.withAlpha (std::abs (sh.tone) * 0.06f * a));
                g.fillPath (sh.path);
            }

            // shadow, then bright edge, then a hair-thin highlight: reads as real glass
            for (int pass = 0; pass < 3; ++pass)
                for (auto& sgm : im.segs)
                {
                    if (sgm.dist > reach) continue;
                    const float fade = a * jlimit (0.0f, 1.0f, (reach - sgm.dist) * 6.0f);
                    Line<float> ln (sgm.a, sgm.b);
                    if (pass == 0)
                    {
                        g.setColour (Colours::black.withAlpha (0.55f * fade));
                        g.drawLine (ln.getStart().x + 1.0f, ln.getStart().y + 1.2f, ln.getEnd().x + 1.0f, ln.getEnd().y + 1.2f, sgm.width + 1.2f);
                    }
                    else if (pass == 1)
                    {
                        g.setColour (Colour (0xffdfe8ff).withAlpha (0.55f * fade));
                        g.drawLine (ln, sgm.width);
                    }
                    else
                    {
                        g.setColour (Colours::white.withAlpha (0.85f * fade));
                        g.drawLine (ln, jmax (0.4f, sgm.width * 0.35f));
                    }
                }

            // the white, pulverised point of impact
            ColourGradient dust (Colours::white.withAlpha (0.55f * a), im.centre.x, im.centre.y,
                                 Colours::transparentWhite, im.centre.x + im.radius * 0.07f, im.centre.y, true);
            g.setGradientFill (dust);
            g.fillEllipse (im.centre.x - im.radius * 0.07f, im.centre.y - im.radius * 0.07f, im.radius * 0.14f, im.radius * 0.14f);
        }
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

    const juce::Image& RageRenderer::scaledPhoto (int lvl, int w, int h)
    {
        for (auto& e : scaledCache)
            if (e.lvl == lvl && e.w == w && e.h == h) return e.img;
        if (scaledCache.size() > 6) scaledCache.erase (scaledCache.begin());
        scaledCache.push_back ({ lvl, w, h, getPhoto (lvl).rescaled (w, h, juce::Graphics::mediumResamplingQuality).convertedToFormat (juce::Image::ARGB) });
        return scaledCache.back().img;
    }

    juce::Image RageRenderer::makeEffectImage (int lvl, juce::Rectangle<int> size, float pixel, float rgbShift)
    {
        using namespace juce;
        const auto& src = getPhoto (lvl);
        if (! src.isValid() || size.isEmpty()) return {};

        const int block = jmax (1, roundToInt (pixel));
        const int sw = jmax (8, size.getWidth() / block), sh = jmax (8, size.getHeight() / block);
        const int shift = rgbShift > 0.5f ? jmax (1, roundToInt (rgbShift / (float) block)) : 0;

        ++cacheClock;
        for (auto& e : effectCache)
            if (e.lvl == lvl && e.w == sw && e.h == sh && e.shift == shift)
            {
                e.used = cacheClock;
                return e.img;
            }

        const auto& small = scaledPhoto (lvl, sw, sh);
        Image out = small;
        if (shift > 0)
        {
            out = Image (Image::ARGB, sw, sh, false);
            const Image::BitmapData in (small, Image::BitmapData::readOnly);
            Image::BitmapData dst (out, Image::BitmapData::writeOnly);
            for (int y = 0; y < sh; ++y)
            {
                const int ys = jlimit (0, sh - 1, y + (shift > 2 ? (y % 7 == 0 ? 1 : 0) : 0));
                auto* row = reinterpret_cast<PixelARGB*> (dst.getLinePointer (y));
                auto* rowR = reinterpret_cast<const PixelARGB*> (in.getLinePointer (ys));
                auto* rowG = reinterpret_cast<const PixelARGB*> (in.getLinePointer (y));
                for (int x = 0; x < sw; ++x)
                {
                    const auto& pr = rowR[jlimit (0, sw - 1, x + shift)];
                    const auto& pg = rowG[x];
                    const auto& pb = rowG[jlimit (0, sw - 1, x - shift)];
                    row[x].setARGB (255, pr.getRed(), pg.getGreen(), pb.getBlue());
                }
            }
        }
        if (effectCache.size() >= 12)
        {
            auto oldest = std::min_element (effectCache.begin(), effectCache.end(), [] (auto& a, auto& b) { return a.used < b.used; });
            effectCache.erase (oldest);
        }
        effectCache.push_back ({ lvl, sw, sh, block, shift, out, cacheClock });
        return out;
    }

    const juce::Image& RageRenderer::scaledCaption (int lvl, int w, int h)
    {
        for (auto& e : captionCache)
            if (e.lvl == lvl && e.w == w && e.h == h) return e.img;
        if (captionCache.size() > 6) captionCache.erase (captionCache.begin());
        const auto& img = getPhoto (lvl);
        const int sy = juce::roundToInt ((float) img.getHeight() * kCaptionTop);
        auto part = img.getClippedImage ({ 0, sy, img.getWidth(), img.getHeight() - sy });
        captionCache.push_back ({ lvl, w, h, part.rescaled (juce::jmax (1, w), juce::jmax (1, h), juce::Graphics::highResamplingQuality) });
        return captionCache.back().img;
    }

    void RageRenderer::drawLevel (juce::Graphics& g, juce::Rectangle<float> area, int lvl, float alpha)
    {
        using namespace juce;
        if (alpha <= 0.001f) return;
        const auto look = lvl == level ? lookForAmount (amount) : lookForLevel (lvl);
        const float boost = 1.0f + 2.2f * burst;
        auto dest = getPhotoBounds (area, lvl);

        // jitter
        Random r ((int64) frameSeed);
        const float gi = glitchIntensity();
        const float jitter = (lvl == 0 ? 0.0f : (float) lvl * 1.5f) * boost * gi;
        dest = dest.translated ((r.nextFloat() - 0.5f) * jitter, (r.nextFloat() - 0.5f) * jitter * 0.5f);

        const float pixel = juce::jmin (12.0f, look.pixel * (1.0f + 1.2f * burst));
        const float rgb = look.rgb * boost * (0.35f + 0.65f * gi);
        auto img = makeEffectImage (lvl, dest.toNearestInt(), pixel, rgb);
        if (! img.isValid()) return;

        g.saveState();
        g.setOpacity (alpha);
        g.setImageResamplingQuality (pixel > 1.5f ? Graphics::lowResamplingQuality : Graphics::highResamplingQuality);
        g.drawImage (img, dest, RectanglePlacement::stretchToFit);

        // displaced slices
        const int slices = (int) ((float) look.slices * boost * gi);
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
            const auto d = capDest.toNearestInt();
            const auto& cap = scaledCaption (lvl, d.getWidth(), d.getHeight());
            ignoreUnused (sh);
            g.saveState();
            // light chromatic ghost for the glitch feel (does not hurt legibility)
            if (lvl > 0)
            {
                const float off = 1.5f + (float) lvl + 3.0f * burst;
                g.setOpacity (alpha * 0.30f);
                g.drawImageAt (cap, d.getX() - roundToInt (off), d.getY());
            }
            g.setOpacity (alpha);
            g.drawImageAt (cap, d.getX(), d.getY());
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

        const auto look = lookForAmount (amount);
        const float boost = 1.0f + 2.5f * burst;
        Random r ((int64) frameSeed ^ 0x5a5a5a5a);

        // scanlines (around the photo only: across the whole window they cost a lot and are barely visible)
        {
            auto scan = area;
            if (! lastPhotoArea.isEmpty() && area.contains (lastPhotoArea.getCentre()))
                scan = getPhotoBounds (lastPhotoArea, level).expanded (12.0f).getIntersection (area);
            g.setColour (Colours::black.withAlpha (0.06f * s * (0.5f + 0.5f * (float) level)));
            RectangleList<float> lines;
            for (float y = scan.getY(); y < scan.getBottom(); y += 3.0f)
                lines.addWithoutMerging ({ scan.getX(), y, scan.getWidth(), 1.0f });
            g.fillRectList (lines);
        }

        // digital noise blocks
        const float gi = glitchIntensity();
        const int noise = (int) ((float) look.noise * boost * s * gi);
        const Colour noiseCols[] { Colours::white, Theme::purpleHi, Theme::red, Colour (0xff2fe0ea), Colours::black };
        for (int i = 0; i < noise; ++i)
        {
            const float w = 2.0f + r.nextFloat() * (level == 2 ? 60.0f : 18.0f);
            const float h = 1.0f + r.nextFloat() * (level == 2 ? 6.0f : 3.0f);
            const float x = area.getX() + r.nextFloat() * area.getWidth();
            const float y = area.getY() + r.nextFloat() * area.getHeight();
            g.setColour (noiseCols[r.nextInt (5)].withAlpha ((0.10f + 0.30f * r.nextFloat()) * s));
            g.fillRect (x, y, w, h);
        }

        // horizontal tears
        const int tears = (int) (look.tears * 4.0f * boost * gi);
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
        const float f = flash * juce::jlimit (0.15f, 1.0f, amount / 100.0f);
        if (f > 0.01f)
        {
            ColourGradient grad (Theme::red.withAlpha (0.45f * f * strength), area.getCentreX(), area.getCentreY(),
                                 Theme::red.withAlpha (0.12f * f * strength), area.getX(), area.getY(), true);
            g.setGradientFill (grad);
            g.fillRect (area);
        }

        // vignette (rendered once per size, then copied with the current opacity)
        if (visibility > 0.0f && strength >= 1.0f)
        {
            if (! vignette.isValid() || vignetteArea.getWidth() != area.getWidth() || vignetteArea.getHeight() != area.getHeight())
            {
                vignetteArea = area;
                vignette = Image (Image::ARGB, jmax (1, roundToInt (area.getWidth())), jmax (1, roundToInt (area.getHeight())), true);
                Graphics vg (vignette);
                const auto r = vignette.getBounds().toFloat();
                vg.setGradientFill (ColourGradient (Colours::transparentBlack, r.getCentreX(), r.getCentreY(),
                                                    Colours::black.withAlpha (0.45f), r.getX(), r.getY(), true));
                vg.fillRect (r);
            }
            g.setOpacity (visibility);
            g.drawImageAt (vignette, roundToInt (area.getX()), roundToInt (area.getY()));
            g.setOpacity (1.0f);
        }
    }

    // ============================================================================================
    RageBar::RageBar (juce::AudioProcessorValueTreeState& state) : apvts (state)
    {
        auto* p = apvts.getParameter (ID::rageAmount);
        amountAttachment = std::make_unique<juce::ParameterAttachment> (*p, [this] (float v)
        {
            paramAmount = v;
            if (! dragging) shownAmount = v;
            repaint();
        }, apvts.undoManager);
        amountAttachment->sendInitialUpdate();

        for (auto* k : { &mixKnob, &outKnob })
        {
            k->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            k->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 14);
            k->setColour (juce::Slider::rotarySliderFillColourId, Theme::red);
            addAndMakeVisible (k);
        }
        mixKnob.setTooltip ("Rage mix (dry/wet)");
        outKnob.setTooltip ("Rage output gain");
        mixAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, ID::rageMix, mixKnob);
        outAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, ID::rageOutput, outKnob);

        randomButton.setClickingTogglesState (true);
        randomButton.setColour (juce::TextButton::buttonOnColourId, Theme::red);
        randomButton.setTooltip ("Random: a new amount on every beat of the song");
        randomAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, ID::rageRandom, randomButton);
        addAndMakeVisible (randomButton);
    }

    RageBar::~RageBar() = default;

    void RageBar::setDisplayedAmount (float a)
    {
        if (dragging) return;
        if (std::abs (a - shownAmount) > 0.05f) { shownAmount += (a - shownAmount) * 0.35f; repaint(); }
    }

    juce::Rectangle<float> RageBar::trackArea() const
    {
        auto r = getLocalBounds().toFloat();
        r.removeFromLeft (110.0f);
        r.removeFromRight (226.0f);
        return r.reduced (16.0f, 0.0f).withTrimmedTop (12.0f).withHeight (18.0f);
    }

    float RageBar::amountToX (float a) const
    {
        const auto t = trackArea();
        return t.getX() + t.getWidth() * juce::jlimit (0.0f, 100.0f, a) / 100.0f;
    }

    float RageBar::xToAmount (float x) const
    {
        const auto t = trackArea();
        return juce::jlimit (0.0f, 100.0f, (x - t.getX()) / t.getWidth() * 100.0f);
    }

    void RageBar::mouseDown (const juce::MouseEvent& e)
    {
        dragging = true;
        amountAttachment->beginGesture();
        shownAmount = xToAmount (e.position.x);
        amountAttachment->setValueAsPartOfGesture (shownAmount);
        repaint();
    }

    void RageBar::mouseDrag (const juce::MouseEvent& e)
    {
        float a = xToAmount (e.position.x);
        if (e.mods.isShiftDown()) a = std::round (a / 5.0f) * 5.0f;
        shownAmount = a;
        amountAttachment->setValueAsPartOfGesture (a);
        repaint();
    }

    void RageBar::mouseUp (const juce::MouseEvent&)
    {
        amountAttachment->endGesture();
        dragging = false;
    }

    void RageBar::mouseDoubleClick (const juce::MouseEvent& e)
    {
        // double-click a zone name: jump to the middle of that zone
        const float a = xToAmount (e.position.x);
        const float centre = a < 35.0f ? 17.5f : (a < 70.0f ? 52.5f : 85.0f);
        amountAttachment->setValueAsCompleteGesture (centre);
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
        g.drawFittedText ("RAGE\n" + String (roundToInt (shownAmount)) + " %", title.toNearestInt(), Justification::centredLeft, 2);

        const auto t = trackArea();
        const float cy = t.getCentreY();
        const float x35 = amountToX (35.0f), x70 = amountToX (70.0f);

        // zone backgrounds
        const Colour zoneCols[] { Colour (0xffff9a3d), Colour (0xffff5a3d), Theme::red };
        const float zx[] { t.getX(), x35, x70, t.getRight() };
        const int zone = rageLevelForAmount (shownAmount);
        for (int i = 0; i < 3; ++i)
        {
            g.setColour (zoneCols[i].withAlpha (i == zone ? 0.25f : 0.08f));
            g.fillRoundedRectangle (Rectangle<float>::leftTopRightBottom (zx[i] + 1.0f, cy - 8.0f, zx[i + 1] - 1.0f, cy + 8.0f), 4.0f);
        }

        // filled track
        g.setColour (Theme::border);
        g.fillRoundedRectangle (t.getX(), cy - 2.5f, t.getWidth(), 5.0f, 2.5f);
        ColourGradient fill (Colour (0xffffb03d), t.getX(), cy, Theme::red, t.getRight(), cy, false);
        g.setGradientFill (fill);
        const float thumbX = amountToX (shownAmount);
        g.fillRoundedRectangle (t.getX(), cy - 2.5f, thumbX - t.getX(), 5.0f, 2.5f);

        // scale: small ticks every 5 %, larger every 10 %, zone borders 35 / 70 %, labels in %
        for (int a = 0; a <= 100; a += 5)
        {
            const float x = amountToX ((float) a);
            const bool border = a == 0 || a == 35 || a == 70 || a == 100;
            const float h = border ? 7.0f : (a % 10 == 0 ? 4.5f : 2.5f);
            g.setColour (Colours::white.withAlpha (border ? 0.7f : 0.35f));
            g.fillRect (x - 0.5f, cy + 9.0f, 1.0f, h);
        }
        g.setFont (Theme::font (10.5f));
        for (int a : { 0, 35, 70, 100 })
        {
            const float x = amountToX ((float) a);
            const bool on = (a == 0 && zone == 0) || (a == 35 && zone == 1) || (a == 70 && zone == 2);
            g.setColour (on ? Theme::redHi : Theme::textDim);
            g.drawText (String (a) + "%", Rectangle<float> (x - 20.0f, cy + 16.0f, 40.0f, 12.0f), Justification::centred);
        }
        g.setColour (Colours::white.withAlpha (0.5f));
        g.fillRect (x35, cy - 9.0f, 1.0f, 18.0f);
        g.fillRect (x70, cy - 9.0f, 1.0f, 18.0f);

        // thumb
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (Theme::red.withAlpha (0.15f * (float) i));
            const float rr = 8.0f + (float) (4 - i) * 3.0f;
            g.fillEllipse (thumbX - rr, cy - rr, rr * 2.0f, rr * 2.0f);
        }
        g.setColour (Colours::white);
        g.fillEllipse (thumbX - 8.0f, cy - 8.0f, 16.0f, 16.0f);
        g.setColour (Theme::red);
        g.fillEllipse (thumbX - 4.0f, cy - 4.0f, 8.0f, 8.0f);

        g.setFont (Theme::font (11.0f));
        g.setColour (Theme::textDim);
        g.drawText ("MIX", mixKnob.getBounds().toFloat().withHeight (12.0f).translated (0, -11.0f), Justification::centred);
        g.drawText ("OUT", outKnob.getBounds().toFloat().withHeight (12.0f).translated (0, -11.0f), Justification::centred);
    }

    void RageBar::resized()
    {
        auto r = getLocalBounds().reduced (8, 4);
        auto right = r.removeFromRight (214);
        randomButton.setBounds (right.removeFromLeft (74).withSizeKeepingCentre (70, 26));
        right.removeFromTop (9);
        mixKnob.setBounds (right.removeFromLeft (70));
        outKnob.setBounds (right);
    }
}
