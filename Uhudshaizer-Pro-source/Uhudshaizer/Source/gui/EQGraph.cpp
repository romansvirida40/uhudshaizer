#include "EQGraph.h"
#include "../core/CurveFitter.h"

namespace uhud::gui
{
    static constexpr float kSpecTop = 12.0f, kSpecBottom = -96.0f;
    static constexpr float kMeterTop = 6.0f, kMeterBottom = -36.0f;

    EQGraph::EQGraph (UhudshaizerAudioProcessor& p, RageRenderer& r) : processor (p), rage (r)
    {
        setWantsKeyboardFocus (true);
        setRepaintsOnMouseActivity (false);

        for (auto* b : { &sketchButton, &grabButton, &matchButton, &instancesButton, &freezeButton })
        {
            addAndMakeVisible (b);
            b->setColour (juce::TextButton::buttonColourId, Theme::bg1.withAlpha (0.85f));
        }
        sketchButton.setTooltip ("EQ Sketch: draw a curve with the mouse, bands are created automatically");
        grabButton.setTooltip ("Spectrum Grab: click a detected peak to create a band and drag it");
        matchButton.setTooltip ("EQ Match: match the spectrum to a reference file or instance");
        instancesButton.setTooltip ("Instance list: other Uhudshaizer instances, overlays, collision detection");
        freezeButton.setTooltip ("Freeze the analyzer");

        sketchButton.setClickingTogglesState (true);
        grabButton.setClickingTogglesState (true);
        freezeButton.setClickingTogglesState (true);
        sketchButton.onClick = [this] { setTool (sketchButton.getToggleState() ? Tool::Sketch : Tool::Normal); };
        grabButton.onClick   = [this] { setTool (grabButton.getToggleState() ? Tool::Grab : Tool::Normal); };
        freezeButton.onClick = [this] { processor.analyzer.settings.freeze = freezeButton.getToggleState(); };
        matchButton.onClick  = [this] { if (onToggleMatchPanel) onToggleMatchPanel(); };
        instancesButton.onClick = [this] { if (onToggleInstancePanel) onToggleInstancePanel(); };

        addAndMakeVisible (rangeBox);
        rangeBox.addItemList ({ "3 dB", "6 dB", "12 dB", "30 dB" }, 1);
        rangeBox.setTooltip ("EQ display range");
        rangeBox.onChange = [this]
        {
            static const float ranges[] { 3.0f, 6.0f, 12.0f, 30.0f };
            setRangeDb (ranges[juce::jlimit (0, 3, rangeBox.getSelectedItemIndex())]);
        };
        const float savedRange = (float) processor.uiSettings.getProperty ("range", 12);
        setRangeDb (savedRange);
        freezeButton.setToggleState (processor.analyzer.settings.freeze, juce::dontSendNotification);
    }

    EQGraph::~EQGraph() = default;

    void EQGraph::setRangeDb (float r)
    {
        rangeDb = r;
        const int idx = r <= 3.0f ? 0 : (r <= 6.0f ? 1 : (r <= 12.0f ? 2 : 3));
        rangeBox.setSelectedItemIndex (idx, juce::dontSendNotification);
        processor.uiSettings.setProperty ("range", r, nullptr);
        refresh();
    }

    void EQGraph::setTool (Tool t)
    {
        tool = t;
        sketchButton.setToggleState (t == Tool::Sketch, juce::dontSendNotification);
        grabButton.setToggleState (t == Tool::Grab, juce::dontSendNotification);
        setMouseCursor (t == Tool::Sketch ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

    void EQGraph::setSelectedBand (int b)
    {
        if (b == selectedBand) return;
        selectedBand = b;
        if (onSelectionChanged) onSelectionChanged (b);
        repaint();
    }

    // ============================================================================================
    // geometry
    void EQGraph::resized()
    {
        auto r = getLocalBounds().toFloat();
        const bool piano = (bool) processor.uiSettings.getProperty ("piano", true);
        meterArea = r.removeFromRight (30.0f).reduced (6.0f, 0.0f).withTrimmedTop (60.0f).withTrimmedBottom (24.0f);
        r.removeFromRight (34.0f);        // meter labels
        r.removeFromLeft (38.0f);         // gain labels
        r.removeFromTop (8.0f);
        auto bottom = r.removeFromBottom (piano ? 36.0f : 22.0f);
        pianoArea = piano ? bottom.removeFromBottom (14.0f) : juce::Rectangle<float>();
        plot = r;

        auto tools = getLocalBounds().withTrimmedLeft (46).withTrimmedTop (14).removeFromTop (24);
        for (auto* b : { &sketchButton, &grabButton, &matchButton, &instancesButton, &freezeButton })
        {
            b->setBounds (tools.removeFromLeft (b == &instancesButton ? 78 : 60));
            tools.removeFromLeft (4);
        }
        rangeBox.setBounds ((int) plot.getRight() - 80, 14, 76, 26);
        refresh();
    }

    float EQGraph::freqToX (float f) const noexcept
    {
        return plot.getX() + plot.getWidth() * std::log (juce::jmax (1.0f, f) / viewMinHz) / std::log (viewMaxHz / viewMinHz);
    }

    float EQGraph::xToFreq (float x) const noexcept
    {
        return viewMinHz * std::pow (viewMaxHz / viewMinHz, (x - plot.getX()) / plot.getWidth());
    }

    float EQGraph::gainToY (float db) const noexcept
    {
        const float inner = plot.getHeight() * 0.86f;
        return plot.getCentreY() - db / rangeDb * inner * 0.5f;
    }

    float EQGraph::yToGain (float y) const noexcept
    {
        const float inner = plot.getHeight() * 0.86f;
        return (plot.getCentreY() - y) / (inner * 0.5f) * rangeDb;
    }

    float EQGraph::specToY (float db) const noexcept
    {
        return juce::jmap (db, kSpecBottom, kSpecTop, plot.getBottom(), plot.getY());
    }

    float EQGraph::meterToY (float db) const noexcept
    {
        return juce::jmap (juce::jlimit (kMeterBottom, kMeterTop, db), kMeterBottom, kMeterTop, meterArea.getBottom(), meterArea.getY());
    }

    juce::Point<float> EQGraph::nodePosition (const BandParams& p) const noexcept
    {
        const float x = freqToX (p.freq);
        const float db = p.typeHasGain() ? p.gain : juce::jlimit (-rangeDb, rangeDb, qToDisplayDb (p.q) * rangeDb / 12.0f);
        return { x, gainToY (juce::jlimit (-rangeDb * 1.1f, rangeDb * 1.1f, db)) };
    }

    int EQGraph::hitTestNode (juce::Point<float> pos) const
    {
        int best = -1;
        float bestD = 12.0f;
        for (int b = 0; b < kNumBands; ++b)
        {
            if (! bands[(size_t) b].used) continue;
            const float d = nodePosition (bands[(size_t) b]).getDistanceFrom (pos);
            if (d < bestD || (d <= bestD + 0.01f && b == selectedBand)) { bestD = d; best = b; }
        }
        return best;
    }

    // ============================================================================================
    void EQGraph::refresh()
    {
        bands = processor.readBandParams();
        for (int b = 0; b < kNumBands; ++b)
            dynGain[(size_t) b] = bands[(size_t) b].dynamic ? processor.getDynamicGainDb (b) : 0.0f;

        const auto mode = processor.getActiveProcessingMode();
        const double fs = processor.getCurrentSampleRate() * (mode == ProcessingMode::NaturalPhase ? 2.0 : 1.0);
        const bool analog = mode == ProcessingMode::LinearPhase;
        // spectral-dynamic bands act per bin, so their curve shows the static setting
        std::array<float, kNumBands> curveDyn = dynGain;
        for (int b = 0; b < kNumBands; ++b)
            if (bands[(size_t) b].spectral || ! bands[(size_t) b].typeHasGain() || analog) curveDyn[(size_t) b] = 0.0f;

        staticCalc.build (bands, fs, analog);
        dynamicCalc.build (bands, fs, analog, curveDyn.data());

        if (plot.isEmpty()) return;

        const float step = 2.0f;
        const int n = (int) (plot.getWidth() / step) + 2;
        const float zeroY = gainToY (0.0f);
        std::vector<double> total ((size_t) n, 0.0);

        for (int b = 0; b < kNumBands; ++b)
        {
            auto& path = bandPaths[(size_t) b];
            auto& fill = bandFills[(size_t) b];
            auto& range = rangePaths[(size_t) b];
            path.clear(); fill.clear(); range.clear();
            const auto& p = bands[(size_t) b];
            if (! p.used) continue;

            BandParams rangeParams = p;
            BandDesign rangeDesign;
            const bool showRange = p.dynamic && p.typeHasGain() && std::abs (p.dynRange) > 0.01f;
            if (showRange) rangeDesign = FilterMath::design (rangeParams, p.gain + p.dynRange, fs);

            for (int i = 0; i < n; ++i)
            {
                const float x = plot.getX() + (float) i * step;
                const double f = xToFreq (x);
                const double db = dynamicCalc.bandDb (b, f);
                if (p.isActive()) total[(size_t) i] += db;
                const float y = juce::jlimit (plot.getY() - 20.0f, plot.getBottom() + 20.0f, gainToY ((float) db));
                if (i == 0) { path.startNewSubPath (x, y); fill.startNewSubPath (x, zeroY); fill.lineTo (x, y); }
                else        { path.lineTo (x, y); fill.lineTo (x, y); }

                if (showRange)
                {
                    const double rdb = juce::Decibels::gainToDecibels (FilterMath::magnitude (rangeDesign, f, fs, analog), -200.0);
                    const float ry = juce::jlimit (plot.getY() - 20.0f, plot.getBottom() + 20.0f, gainToY ((float) rdb));
                    if (i == 0) range.startNewSubPath (x, ry); else range.lineTo (x, ry);
                }
            }
            fill.lineTo (plot.getX() + (float) (n - 1) * step, zeroY);
            fill.closeSubPath();
        }

        totalPath.clear(); totalFill.clear();
        for (int i = 0; i < n; ++i)
        {
            const float x = plot.getX() + (float) i * step;
            const float y = juce::jlimit (plot.getY() - 20.0f, plot.getBottom() + 20.0f, gainToY ((float) total[(size_t) i]));
            if (i == 0) { totalPath.startNewSubPath (x, y); totalFill.startNewSubPath (x, plot.getBottom()); totalFill.lineTo (x, y); }
            else        { totalPath.lineTo (x, y); totalFill.lineTo (x, y); }
        }
        totalFill.lineTo (plot.getX() + (float) (n - 1) * step, plot.getBottom());
        totalFill.closeSubPath();

        if (tool == Tool::Grab)
            peaks = processor.analyzer.findPeaks (processor.analyzer.settings.showPost ? Analyzer::Post : Analyzer::Pre, 14);
        else
            peaks.clear();

        // meters (decay)
        auto decay = [] (float& m, float& hold, float peak)
        {
            const float db = juce::Decibels::gainToDecibels (peak, -100.0f);
            m = db > m ? db : m - 1.2f;
            hold = db > hold ? db : hold - 0.25f;
        };
        decay (meterL, meterHoldL, processor.outputPeak[0].exchange (0.0f));
        decay (meterR, meterHoldR, processor.outputPeak[1].exchange (0.0f));

        repaint();
    }

    // ============================================================================================
    // painting
    void EQGraph::paint (juce::Graphics& g)
    {
        using namespace juce;
        auto bounds = getLocalBounds().toFloat();
        ColourGradient bg (Theme::bg1, 0, bounds.getY(), Colour (0xff0d0818), 0, bounds.getBottom(), false);
        g.setGradientFill (bg);
        g.fillRoundedRectangle (bounds.reduced (6.0f, 0.0f), 12.0f);
        g.setColour (Theme::border.withAlpha (0.6f));
        g.drawRoundedRectangle (bounds.reduced (6.0f, 0.0f), 12.0f, 1.0f);

        paintGrid (g);

        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (plot.toNearestInt());
            paintSpectrum (g);
            paintOverlays (g);
            paintCurves (g);
            paintNodes (g);
            // Rage Mode: the photo sits ON TOP of the EQ (the EQ keeps working underneath and from the band panel)
            rage.paintPhoto (g, plot.withTrimmedBottom (rage.isActive() ? 76.0f : 0.0f).withTrimmedTop (4.0f));
        }

        paintLabels (g);
        if (! pianoArea.isEmpty()) paintPiano (g);
        paintMeter (g);
        paintInfo (g);

        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (plot.toNearestInt());
            rage.paintOverlay (g, plot, 1.0f);
            rage.paintCaption (g);
        }
    }

    void EQGraph::paintGrid (juce::Graphics& g)
    {
        using namespace juce;
        g.setColour (Colour (0xff09070f));
        g.fillRect (plot);

        static const float freqs[] { 10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 200, 300, 400, 500, 600, 700, 800, 900,
                                     1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000, 9000, 10000, 20000, 30000 };
        for (auto f : freqs)
        {
            if (f < viewMinHz || f > viewMaxHz) continue;
            const bool major = f == 100.0f || f == 1000.0f || f == 10000.0f;
            g.setColour (major ? Theme::grid.brighter (0.35f) : Theme::grid);
            g.fillRect (freqToX (f), plot.getY(), 1.0f, plot.getHeight());
        }

        const float step = rangeDb <= 3 ? 1.0f : rangeDb <= 6 ? 2.0f : rangeDb <= 12 ? 6.0f : 10.0f;
        for (float db = -rangeDb; db <= rangeDb + 0.01f; db += step)
        {
            g.setColour (std::abs (db) < 0.01f ? Theme::purpleDim.withAlpha (0.8f) : Theme::grid);
            g.fillRect (plot.getX(), gainToY (db), plot.getWidth(), 1.0f);
        }
    }

    juce::Path EQGraph::spectrumPath (const std::vector<float>& db, bool closed) const
    {
        juce::Path p;
        bool started = false;
        for (int i = 0; i < Analyzer::kDisplayPoints; ++i)
        {
            const float f = Analyzer::pointToFrequency (i);
            if (f < viewMinHz * 0.8f || f > viewMaxHz * 1.25f) continue;
            const float x = freqToX (f);
            const float y = juce::jlimit (plot.getY(), plot.getBottom() + 2.0f, specToY (db[(size_t) i]));
            if (! started)
            {
                if (closed) { p.startNewSubPath (x, plot.getBottom() + 2.0f); p.lineTo (x, y); }
                else p.startNewSubPath (x, y);
                started = true;
            }
            else p.lineTo (x, y);
        }
        if (closed && started)
        {
            p.lineTo (plot.getRight() + 2.0f, plot.getBottom() + 2.0f);
            p.closeSubPath();
        }
        return p;
    }

    void EQGraph::paintSpectrum (juce::Graphics& g)
    {
        using namespace juce;
        auto& an = processor.analyzer;
        if (! an.settings.enabled) return;

        if (an.settings.showPre)
        {
            const auto pre = spectrumPath (an.getSpectrum (Analyzer::Pre), true);
            g.setColour (Theme::purpleDim.withAlpha (an.settings.showPost ? 0.28f : 0.4f));
            g.fillPath (pre);
            g.setColour (Theme::purpleDim.withAlpha (0.5f));
            g.strokePath (spectrumPath (an.getSpectrum (Analyzer::Pre), false), PathStrokeType (1.0f));
        }
        if (an.settings.showPost)
        {
            const auto post = spectrumPath (an.getSpectrum (Analyzer::Post), true);
            ColourGradient grad (Theme::purple.withAlpha (0.45f), 0, plot.getY() + plot.getHeight() * 0.3f,
                                 Theme::purple.withAlpha (0.05f), 0, plot.getBottom(), false);
            g.setGradientFill (grad);
            g.fillPath (post);
            g.setColour (Theme::purpleHi.withAlpha (0.65f));
            g.strokePath (spectrumPath (an.getSpectrum (Analyzer::Post), false), PathStrokeType (1.0f));
        }
        if (an.settings.showSidechain)
        {
            g.setColour (Colour (0xffffa040).withAlpha (0.8f));
            g.strokePath (spectrumPath (an.getSpectrum (Analyzer::Sidechain), false), PathStrokeType (1.2f));
        }
        if (an.settings.freeze)
        {
            g.setColour (Theme::textDim);
            g.setFont (Theme::font (12.0f));
            g.drawText ("ANALYZER FROZEN", plot.reduced (10.0f).removeFromBottom (18.0f), Justification::bottomLeft);
        }
    }

    void EQGraph::paintOverlays (juce::Graphics& g)
    {
        using namespace juce;
        auto& an = processor.analyzer;
        const float tilt = an.settings.tiltDbPerOct;
        auto withTilt = [tilt] (std::vector<float> v)
        {
            for (int i = 0; i < (int) v.size(); ++i)
                v[(size_t) i] += tilt * std::log2 (Analyzer::pointToFrequency (i) / 1000.0f);
            return v;
        };

        // other instance
        InstanceRegistry::Entry other;
        if (overlayInstance >= 0 && processor.registry->getEntry (overlayInstance, other) && other.spectrum.size() == (size_t) Analyzer::kDisplayPoints)
        {
            const auto spec = withTilt (other.spectrum);
            g.setColour (Colour (0xff2fe0ea).withAlpha (0.7f));
            g.strokePath (spectrumPath (spec, false), PathStrokeType (1.3f));

            // collision detection: both spectra strong at the same frequencies
            if ((bool) processor.uiSettings.getProperty ("collision", false))
            {
                const auto& mine = an.getSpectrum (Analyzer::Post);
                const float myMax = *std::max_element (mine.begin(), mine.end());
                const float otherMax = *std::max_element (spec.begin(), spec.end());
                for (int i = 0; i < Analyzer::kDisplayPoints - 1; ++i)
                {
                    const float a = mine[(size_t) i] - myMax, b = spec[(size_t) i] - otherMax;
                    const float score = jlimit (0.0f, 1.0f, (24.0f + jmin (a, b)) / 18.0f);
                    if (score <= 0.05f) continue;
                    const float x0 = freqToX (Analyzer::pointToFrequency (i)), x1 = freqToX (Analyzer::pointToFrequency (i + 1));
                    g.setColour (Theme::red.withAlpha (0.35f * score));
                    g.fillRect (Rectangle<float>::leftTopRightBottom (x0, plot.getBottom() - 6.0f - 30.0f * score, x1 + 0.5f, plot.getBottom()));
                }
                g.setColour (Theme::redHi);
                g.setFont (Theme::font (11.0f));
                g.drawText ("COLLISION: " + other.name, plot.reduced (8.0f).removeFromBottom (14.0f), Justification::bottomRight);
            }

            // its EQ curve
            if (other.eqCurve.size() == (size_t) Analyzer::kDisplayPoints)
            {
                Path p;
                for (int i = 0; i < Analyzer::kDisplayPoints; ++i)
                {
                    const float x = freqToX (Analyzer::pointToFrequency (i));
                    const float y = gainToY (other.eqCurve[(size_t) i]);
                    if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
                }
                Path dashed;
                const float dashes[] { 5.0f, 4.0f };
                PathStrokeType (1.2f).createDashedStroke (dashed, p, dashes, 2);
                g.setColour (Colour (0xff2fe0ea).withAlpha (0.6f));
                g.fillPath (dashed);
            }
        }

        // EQ match
        if (showMatch)
        {
            auto& m = processor.eqMatch;
            if (m.hasReference())
            {
                g.setColour (Colour (0xffffa040).withAlpha (0.85f));
                g.strokePath (spectrumPath (withTilt (m.getReference()), false), PathStrokeType (1.4f));
            }
            if (m.hasCurrent())
            {
                g.setColour (Colour (0xff46f07c).withAlpha (0.8f));
                g.strokePath (spectrumPath (withTilt (m.getCurrent()), false), PathStrokeType (1.4f));
            }
            const auto curve = m.computeMatchCurve();
            if (! curve.empty())
            {
                Path p;
                for (int i = 0; i < Analyzer::kDisplayPoints; ++i)
                {
                    const float x = freqToX (Analyzer::pointToFrequency (i));
                    const float y = gainToY (curve[(size_t) i]);
                    if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
                }
                Path dashed;
                const float dashes[] { 6.0f, 4.0f };
                PathStrokeType (1.8f).createDashedStroke (dashed, p, dashes, 2);
                g.setColour (Colour (0xffffe040));
                g.fillPath (dashed);
            }
        }
    }

    void EQGraph::paintCurves (juce::Graphics& g)
    {
        using namespace juce;
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto& p = bands[(size_t) b];
            if (! p.used) continue;
            const auto col = Theme::bandColour (b);
            const bool sel = b == selectedBand;
            const float alpha = p.bypass ? 0.25f : 1.0f;

            ColourGradient grad (col.withAlpha (0.28f * alpha), 0, plot.getY(), col.withAlpha (0.04f * alpha), 0, plot.getBottom(), false);
            g.setGradientFill (grad);
            g.fillPath (bandFills[(size_t) b]);

            if (! rangePaths[(size_t) b].isEmpty())
            {
                Path dashed;
                const float dashes[] { 3.0f, 3.0f };
                PathStrokeType (1.0f).createDashedStroke (dashed, rangePaths[(size_t) b], dashes, 2);
                g.setColour (col.withAlpha (0.6f * alpha));
                g.fillPath (dashed);
            }

            g.setColour (col.withAlpha ((sel ? 0.95f : 0.6f) * alpha));
            g.strokePath (bandPaths[(size_t) b], PathStrokeType (sel ? 2.0f : 1.4f));
        }

        // total curve with glow
        g.setColour (Theme::purpleHi.withAlpha (0.18f));
        g.strokePath (totalPath, PathStrokeType (6.0f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (Colour (0xffe8dcff));
        g.strokePath (totalPath, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));

        if (dragMode == DragMode::Sketch && sketch.size() > 1)
        {
            Path s;
            s.startNewSubPath (sketch.front());
            for (auto& pt : sketch) s.lineTo (pt);
            g.setColour (Colour (0xffffe040));
            g.strokePath (s, PathStrokeType (2.5f, PathStrokeType::curved, PathStrokeType::rounded));
        }
    }

    void EQGraph::paintNodes (juce::Graphics& g)
    {
        using namespace juce;
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto& p = bands[(size_t) b];
            if (! p.used) continue;
            const auto pos = nodePosition (p);
            const auto col = Theme::bandColour (b);
            const bool sel = b == selectedBand, hover = b == hoverBand;
            const float r = sel ? 9.0f : 7.5f;

            // dynamic activity bar
            if (p.dynamic && p.typeHasGain())
            {
                const float y0 = gainToY (p.gain), y1 = gainToY (p.gain + p.dynRange);
                g.setColour (col.withAlpha (0.25f));
                g.fillRoundedRectangle (Rectangle<float>::leftTopRightBottom (pos.x - 2.5f, jmin (y0, y1), pos.x + 2.5f, jmax (y0, y1)), 2.5f);
                const float yd = gainToY (p.gain + dynGain[(size_t) b]);
                g.setColour (col);
                g.fillRect (pos.x - 7.0f, yd - 1.0f, 14.0f, 2.0f);
            }

            for (int i = 3; i >= 1; --i)
            {
                g.setColour (col.withAlpha ((sel || hover ? 0.16f : 0.08f) * (float) i));
                const float gr = r + (float) (4 - i) * 3.0f;
                g.fillEllipse (pos.x - gr, pos.y - gr, gr * 2.0f, gr * 2.0f);
            }
            g.setColour (p.bypass ? Theme::panelHi : col);
            g.fillEllipse (pos.x - r, pos.y - r, r * 2.0f, r * 2.0f);
            g.setColour (sel ? Colours::white : Colours::white.withAlpha (0.7f));
            g.drawEllipse (pos.x - r, pos.y - r, r * 2.0f, r * 2.0f, sel ? 2.2f : 1.4f);

            // stereo / mode letters
            String tag;
            if (p.stereo == StereoMode::Left) tag = "L";
            else if (p.stereo == StereoMode::Right) tag = "R";
            else if (p.stereo == StereoMode::Mid) tag = "M";
            else if (p.stereo == StereoMode::Side) tag = "S";
            if (p.solo) tag = "solo";
            if (tag.isNotEmpty())
            {
                g.setColour (Colours::white);
                g.setFont (Theme::font (10.0f, true));
                g.drawText (tag, Rectangle<float> (pos.x - 20.0f, pos.y + r + 2.0f, 40.0f, 12.0f), Justification::centred);
            }
            if (p.spectral && p.dynamic)
            {
                g.setColour (col);
                g.setFont (Theme::font (9.0f, true));
                g.drawText ("SPEC", Rectangle<float> (pos.x - 20.0f, pos.y - r - 14.0f, 40.0f, 12.0f), Justification::centred);
            }
        }

        // Spectrum Grab peaks
        for (auto& pk : peaks)
        {
            const float x = freqToX (pk.freq), y = specToY (pk.db);
            const bool near = mousePos.getDistanceFrom ({ x, y }) < 14.0f;
            Path tri;
            tri.addTriangle (x - 5.0f, y - 12.0f, x + 5.0f, y - 12.0f, x, y - 4.0f);
            g.setColour (near ? Colour (0xffffe040) : Colours::white.withAlpha (0.7f));
            g.fillPath (tri);
            if (near)
            {
                g.setFont (Theme::font (11.0f));
                g.drawText (String (pk.freq, 0) + " Hz", Rectangle<float> (x - 40.0f, y - 28.0f, 80.0f, 14.0f), Justification::centred);
            }
        }
    }

    void EQGraph::paintLabels (juce::Graphics& g)
    {
        using namespace juce;
        g.setFont (Theme::font (12.0f));
        g.setColour (Theme::textDim);

        const float step = rangeDb <= 3 ? 1.0f : rangeDb <= 6 ? 2.0f : rangeDb <= 12 ? 6.0f : 10.0f;
        for (float db = -rangeDb; db <= rangeDb + 0.01f; db += step)
        {
            const String t = db > 0 ? "+" + String ((int) db) : String ((int) db);
            g.drawText (t, Rectangle<float> (plot.getX() - 38.0f, gainToY (db) - 8.0f, 32.0f, 16.0f), Justification::centredRight);
        }

        static const std::pair<float, const char*> labels[] { { 20.0f, "20" }, { 50.0f, "50" }, { 100.0f, "100" }, { 200.0f, "200" },
                                                              { 500.0f, "500" }, { 1000.0f, "1k" }, { 2000.0f, "2k" }, { 5000.0f, "5k" },
                                                              { 10000.0f, "10k" }, { 20000.0f, "20k" } };
        for (auto& [f, t] : labels)
        {
            if (f < viewMinHz * 0.99f || f > viewMaxHz * 1.01f) continue;
            g.drawText (t, Rectangle<float> (freqToX (f) - 24.0f, plot.getBottom() + 3.0f, 48.0f, 16.0f), Justification::centred);
        }

        // meter scale
        for (float db : { 6.0f, 0.0f, -6.0f, -12.0f, -18.0f, -24.0f, -30.0f })
        {
            const String t = db > 0 ? "+" + String ((int) db) : String ((int) db);
            g.drawText (t, Rectangle<float> (meterArea.getX() - 36.0f, meterToY (db) - 8.0f, 30.0f, 16.0f), Justification::centredRight);
        }
    }

    void EQGraph::paintPiano (juce::Graphics& g)
    {
        using namespace juce;
        g.setColour (Theme::bg0);
        g.fillRect (pianoArea);
        const float selFreq = isPositiveAndBelow (selectedBand, kNumBands) && bands[(size_t) selectedBand].used ? bands[(size_t) selectedBand].freq : -1.0f;
        const int selNote = selFreq > 0 ? roundToInt (69.0f + 12.0f * std::log2 (selFreq / 440.0f)) : -1000;

        for (int pass = 0; pass < 2; ++pass)
            for (int note = 0; note < 136; ++note)
            {
                const int pc = note % 12;
                const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
                if ((pass == 0) == black) continue;
                const float f0 = 440.0f * std::exp2 ((note - 69 - 0.5f) / 12.0f);
                const float f1 = 440.0f * std::exp2 ((note - 69 + 0.5f) / 12.0f);
                const float x0 = freqToX (f0), x1 = freqToX (f1);
                if (x1 < plot.getX() || x0 > plot.getRight()) continue;
                auto key = Rectangle<float>::leftTopRightBottom (jmax (plot.getX(), x0), pianoArea.getY(), jmin (plot.getRight(), x1), pianoArea.getBottom());
                if (black) key = key.withHeight (pianoArea.getHeight() * 0.62f);
                g.setColour (note == selNote ? Theme::bandColour (selectedBand) : (black ? Colour (0xff111018) : Colour (0xff9a96a8)));
                g.fillRect (key.reduced (0.25f, 0.0f));
                if (pc == 0 && ! black && x1 - x0 > 3.0f && note >= 12)
                {
                    g.setColour (Colour (0xff2a2733));
                    g.setFont (Theme::font (8.0f));
                    g.drawText ("C" + String (note / 12 - 1), key.translated (0, 0), Justification::centredBottom);
                }
            }
    }

    void EQGraph::paintMeter (juce::Graphics& g)
    {
        using namespace juce;
        auto r = meterArea;
        g.setColour (Theme::bg0);
        g.fillRoundedRectangle (r, 3.0f);
        const float w = (r.getWidth() - 2.0f) * 0.5f;
        auto drawBar = [&] (Rectangle<float> bar, float db, float hold)
        {
            const float y = meterToY (db);
            ColourGradient grad (Colour (0xffff3b30), 0, meterToY (6.0f), Colour (0xff1e8f4e), 0, meterToY (-36.0f), false);
            grad.addColour (0.15, Colour (0xffffd60a));
            grad.addColour (0.35, Colour (0xffb8f53d));
            g.setGradientFill (grad);
            if (db > kMeterBottom)
                g.fillRect (Rectangle<float>::leftTopRightBottom (bar.getX(), y, bar.getRight(), bar.getBottom()));
            if (hold > kMeterBottom)
            {
                g.setColour (hold > 0.0f ? Theme::red : Colours::white.withAlpha (0.8f));
                g.fillRect (bar.getX(), meterToY (hold) - 1.0f, bar.getWidth(), 2.0f);
            }
        };
        drawBar (r.withWidth (w), meterL, meterHoldL);
        drawBar (r.withTrimmedLeft (w + 2.0f), meterR, meterHoldR);
    }

    juce::String EQGraph::noteName (float hz)
    {
        static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const float midi = 69.0f + 12.0f * std::log2 (juce::jmax (1.0f, hz) / 440.0f);
        const int n = juce::roundToInt (midi);
        const int cents = juce::roundToInt ((midi - (float) n) * 100.0f);
        return juce::String (names[((n % 12) + 12) % 12]) + juce::String (n / 12 - 1)
             + (cents != 0 ? (cents > 0 ? " +" : " ") + juce::String (cents) + "c" : juce::String());
    }

    void EQGraph::paintInfo (juce::Graphics& g)
    {
        using namespace juce;
        const int b = hoverBand >= 0 ? hoverBand : selectedBand;
        String text;
        Colour col = Theme::textDim;

        if (isPositiveAndBelow (b, kNumBands) && bands[(size_t) b].used)
        {
            const auto& p = bands[(size_t) b];
            col = Theme::bandColour (b);
            const String f = p.freq >= 1000.0f ? String (p.freq / 1000.0f, 2) + " kHz" : String (p.freq, 0) + " Hz";
            text = f + "   ";
            if (p.typeHasGain()) text += (p.gain >= 0 ? "+" : "") + String (p.gain, 1) + " dB   ";
            text += String (p.q, 2) + " Q   " + noteName (p.freq);
        }
        else if (mouseInside && plot.contains (mousePos))
        {
            const float f = xToFreq (mousePos.x);
            text = (f >= 1000.0f ? String (f / 1000.0f, 2) + " kHz" : String (f, 0) + " Hz") + "   "
                 + String (yToGain (mousePos.y), 1) + " dB   " + noteName (f);
        }
        if (text.isEmpty()) return;

        g.setFont (Theme::font (13.0f));
        const float w = (float) GlyphArrangement::getStringWidthInt (g.getCurrentFont(), text) + 44.0f;
        auto box = Rectangle<float> (rangeBox.getX() - 10.0f - w, 14.0f, w, 26.0f);
        g.setColour (Theme::bg0.withAlpha (0.85f));
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (Theme::border);
        g.drawRoundedRectangle (box, 6.0f, 1.0f);
        g.setColour (col);
        g.fillEllipse (box.getX() + 10.0f, box.getCentreY() - 5.0f, 10.0f, 10.0f);
        g.setColour (Theme::text);
        g.drawText (text, box.withTrimmedLeft (28.0f), Justification::centredLeft);
    }

    // ============================================================================================
    // interaction
    void EQGraph::setParam (int band, const char* suffix, float value)
    {
        if (auto* p = processor.apvts.getParameter (ID::band (band, suffix)))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    }

    void EQGraph::beginGestures (int band)
    {
        processor.undoManager.beginNewTransaction ("Edit band " + juce::String (band + 1));
        for (auto* s : { ID::freq, ID::gain, ID::q })
            if (auto* p = processor.apvts.getParameter (ID::band (band, s))) p->beginChangeGesture();
    }

    void EQGraph::endGestures (int band)
    {
        for (auto* s : { ID::freq, ID::gain, ID::q })
            if (auto* p = processor.apvts.getParameter (ID::band (band, s))) p->endChangeGesture();
    }

    void EQGraph::mouseMove (const juce::MouseEvent& e)
    {
        mousePos = e.position;
        mouseInside = true;
        const int h = hitTestNode (e.position);
        if (h != hoverBand) hoverBand = h;
        setMouseCursor (h >= 0 ? juce::MouseCursor::DraggingHandCursor
                               : (tool == Tool::Sketch ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor));
        repaint();
    }

    void EQGraph::mouseExit (const juce::MouseEvent&)
    {
        mouseInside = false;
        hoverBand = -1;
        repaint();
    }

    void EQGraph::createBandAt (juce::Point<float> pos)
    {
        const float f = juce::jlimit (10.0f, 30000.0f, xToFreq (pos.x));
        FilterType type = FilterType::Bell;
        float gain = juce::jlimit (-30.0f, 30.0f, yToGain (pos.y));
        if (f < 28.0f) { type = FilterType::HighPass; gain = 0.0f; }
        else if (f > 17000.0f) { type = FilterType::LowPass; gain = 0.0f; }
        const int b = processor.createBand (type, f, gain, type == FilterType::Bell ? 1.0f : 0.7071f);
        if (b >= 0)
        {
            bands = processor.readBandParams();
            setSelectedBand (b);
        }
    }

    void EQGraph::mouseDown (const juce::MouseEvent& e)
    {
        grabKeyboardFocus();
        mousePos = e.position;
        const int hit = hitTestNode (e.position);

        if (e.mods.isPopupMenu())
        {
            if (hit >= 0) { setSelectedBand (hit); showBandMenu (hit); }
            else
            {
                juce::PopupMenu m;
                m.addItem ("Reset frequency zoom", [this] { viewMinHz = 20.0f; viewMaxHz = 20000.0f; refresh(); });
                m.addSeparator();
                for (float r : { 3.0f, 6.0f, 12.0f, 30.0f })
                    m.addItem (juce::String ((int) r) + " dB range", true, rangeDb == r, [this, r] { setRangeDb (r); });
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
            }
            return;
        }

        if (hit >= 0)
        {
            // Alt+click deletes (like most pro EQs)
            if (e.mods.isAltDown() && ! e.mods.isShiftDown())
            {
                processor.deleteBand (hit);
                if (selectedBand == hit) setSelectedBand (-1);
                hoverBand = -1;
                return;
            }

            // MIDI learn: clicking a node arms its frequency parameter
            if (processor.midiLearn.isLearnModeEnabled())
                if (auto* p = processor.apvts.getParameter (ID::band (hit, ID::freq)))
                    processor.midiLearn.armLearn (p->getParameterIndex());

            setSelectedBand (hit);
            dragBand = hit;
            const auto& p = bands[(size_t) hit];
            dragStart = e.position;
            dragStartFreq = p.freq; dragStartGain = p.gain; dragStartQ = p.q;
            dragMode = (e.mods.isCommandDown() || (e.mods.isAltDown() && e.mods.isShiftDown())) ? DragMode::NodeQ : DragMode::Node;
            beginGestures (hit);
            return;
        }

        if (tool == Tool::Grab)
        {
            for (auto& pk : peaks)
            {
                if (e.position.getDistanceFrom ({ freqToX (pk.freq), specToY (pk.db) }) < 14.0f)
                {
                    const int b = processor.createBand (FilterType::Bell, pk.freq, 0.0f, 4.0f);
                    if (b >= 0)
                    {
                        bands = processor.readBandParams();
                        setSelectedBand (b);
                        dragBand = b;
                        dragStart = { freqToX (pk.freq), gainToY (0.0f) };
                        dragStartFreq = pk.freq; dragStartGain = 0.0f; dragStartQ = 4.0f;
                        dragMode = DragMode::Node;
                        beginGestures (b);
                    }
                    return;
                }
            }
        }

        if (tool == Tool::Sketch && plot.contains (e.position))
        {
            dragMode = DragMode::Sketch;
            sketch.clear();
            sketch.push_back (e.position);
            return;
        }

        setSelectedBand (-1);
    }

    void EQGraph::mouseDrag (const juce::MouseEvent& e)
    {
        mousePos = e.position;
        if (dragMode == DragMode::Sketch)
        {
            if (sketch.empty() || std::abs (e.position.x - sketch.back().x) >= 2.0f)
                sketch.push_back ({ juce::jlimit (plot.getX(), plot.getRight(), e.position.x),
                                    juce::jlimit (plot.getY(), plot.getBottom(), e.position.y) });
            repaint();
            return;
        }
        if (dragBand < 0 || dragMode == DragMode::None) return;

        const auto& p = bands[(size_t) dragBand];
        const float speed = e.mods.isShiftDown() ? 0.15f : 1.0f;
        const auto delta = (e.position - dragStart) * speed;

        if (dragMode == DragMode::NodeQ)
        {
            const float q = juce::jlimit (0.025f, 40.0f, dragStartQ * std::exp2 (-delta.y / 60.0f));
            setParam (dragBand, ID::q, q);
        }
        else
        {
            const float startX = freqToX (dragStartFreq);
            const float f = juce::jlimit (10.0f, 30000.0f, xToFreq (startX + delta.x));
            setParam (dragBand, ID::freq, f);

            if (p.typeHasGain())
            {
                const float g = juce::jlimit (-30.0f, 30.0f, yToGain (gainToY (dragStartGain) + delta.y));
                setParam (dragBand, ID::gain, std::abs (g) < 0.15f * rangeDb / 12.0f && ! e.mods.isShiftDown() ? 0.0f : g);
            }
            else
            {
                const float startDb = qToDisplayDb (dragStartQ) * rangeDb / 12.0f;
                const float newDb = yToGain (gainToY (startDb) + delta.y) * 12.0f / rangeDb;
                setParam (dragBand, ID::q, juce::jlimit (0.1f, 40.0f, displayDbToQ (newDb)));
            }
        }
        refresh();
    }

    void EQGraph::mouseUp (const juce::MouseEvent&)
    {
        if (dragMode == DragMode::Sketch)
            finishSketch();
        if (dragBand >= 0)
            endGestures (dragBand);
        dragBand = -1;
        dragMode = DragMode::None;
        repaint();
    }

    void EQGraph::finishSketch()
    {
        if (sketch.size() < 4) { sketch.clear(); return; }

        std::sort (sketch.begin(), sketch.end(), [] (auto& a, auto& b) { return a.x < b.x; });
        const float x0 = sketch.front().x, x1 = sketch.back().x;

        std::vector<float> freqs ((size_t) Analyzer::kDisplayPoints), target ((size_t) Analyzer::kDisplayPoints, 0.0f);
        for (int i = 0; i < Analyzer::kDisplayPoints; ++i)
        {
            const float f = Analyzer::pointToFrequency (i);
            freqs[(size_t) i] = f;
            const float x = freqToX (f);
            if (x < x0 || x > x1) continue;
            auto it = std::lower_bound (sketch.begin(), sketch.end(), x, [] (const juce::Point<float>& p, float v) { return p.x < v; });
            float y;
            if (it == sketch.begin()) y = it->y;
            else if (it == sketch.end()) y = sketch.back().y;
            else
            {
                auto prev = std::prev (it);
                const float t = (it->x - prev->x) > 0.0f ? (x - prev->x) / (it->x - prev->x) : 0.0f;
                y = prev->y + t * (it->y - prev->y);
            }
            target[(size_t) i] = yToGain (y);
        }

        CurveFitter::Options o;
        o.maxBands = 10;
        o.toleranceDb = juce::jmax (0.3f, rangeDb * 0.04f);
        o.minHz = juce::jmax (20.0f, xToFreq (x0));
        o.maxHz = juce::jmin (20000.0f, xToFreq (x1));
        const auto fitted = CurveFitter::fit (freqs, CurveFitter::smoothOctave (freqs, target, 0.15f), o);
        if (! fitted.empty())
            processor.applyBands (fitted, true);
        sketch.clear();
        setSelectedBand (-1);
        refresh();
    }

    void EQGraph::mouseDoubleClick (const juce::MouseEvent& e)
    {
        if (tool == Tool::Sketch) return;
        const int hit = hitTestNode (e.position);
        if (hit >= 0)
        {
            // double-click on a node toggles its bypass
            processor.undoManager.beginNewTransaction ("Toggle band");
            processor.setBandParam (hit, ID::bypass, bands[(size_t) hit].bypass ? 0.0f : 1.0f);
            return;
        }
        if (plot.contains (e.position))
            createBandAt (e.position);
    }

    void EQGraph::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
    {
        const int hit = hitTestNode (e.position);
        const float dir = (w.deltaY != 0.0f ? w.deltaY : w.deltaX) * (w.isReversed ? -1.0f : 1.0f);

        if (hit >= 0 || (selectedBand >= 0 && ! e.mods.isCommandDown() && ! e.mods.isShiftDown() && hitTestNode (e.position) == selectedBand))
        {
            const int b = hit >= 0 ? hit : selectedBand;
            auto* p = processor.apvts.getParameter (ID::band (b, ID::q));
            if (p == nullptr) return;
            const float q = bands[(size_t) b].q;
            const float factor = std::exp2 (dir * (e.mods.isShiftDown() ? 0.4f : 1.6f));
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (0.025f, 40.0f, q * factor)));
            p->endChangeGesture();
            refresh();
            return;
        }

        if (e.mods.isCommandDown() || e.mods.isShiftDown())
        {
            const float lmin = std::log (viewMinHz), lmax = std::log (viewMaxHz);
            const float span = lmax - lmin;
            if (e.mods.isCommandDown())
            {
                // zoom around the mouse
                const float anchor = std::log (xToFreq (e.position.x));
                const float zoom = std::exp (-dir * 0.6f);
                float nmin = anchor - (anchor - lmin) * zoom, nmax = anchor + (lmax - anchor) * zoom;
                if (nmax - nmin < std::log (8.0f)) return;   // at least 3 octaves
                viewMinHz = juce::jlimit (10.0f, 1000.0f, std::exp (nmin));
                viewMaxHz = juce::jlimit (viewMinHz * 8.0f, 30000.0f, std::exp (nmax));
            }
            else
            {
                const float shift = -dir * span * 0.15f;
                if (std::exp (lmin + shift) < 10.0f || std::exp (lmax + shift) > 30000.0f) return;
                viewMinHz = std::exp (lmin + shift);
                viewMaxHz = std::exp (lmax + shift);
            }
            refresh();
        }
    }

    bool EQGraph::keyPressed (const juce::KeyPress& k)
    {
        if ((k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) && selectedBand >= 0)
        {
            processor.deleteBand (selectedBand);
            setSelectedBand (-1);
            return true;
        }
        if (k == juce::KeyPress::escapeKey) { setTool (Tool::Normal); setSelectedBand (-1); return true; }
        return false;
    }

    void EQGraph::showBandMenu (int b)
    {
        using namespace juce;
        const auto p = bands[(size_t) b];
        PopupMenu m, types, slopes, stereo, learn;
        for (int i = 0; i < kNumFilterTypes; ++i)
            types.addItem (filterTypeNames()[i], true, (int) p.type == i, [this, b, i] { processor.setBandParam (b, ID::type, (float) i); });
        for (int i = 0; i < slopeNames().size(); ++i)
            slopes.addItem (slopeNames()[i], p.typeHasSlope(), p.slopeIndex == i, [this, b, i] { processor.setBandParam (b, ID::slope, (float) i); });
        for (int i = 0; i < stereoModeNames().size(); ++i)
            stereo.addItem (stereoModeNames()[i], true, (int) p.stereo == i, [this, b, i] { processor.setBandParam (b, ID::stereo, (float) i); });
        for (auto* s : { ID::freq, ID::gain, ID::q, ID::dynRange, ID::threshold })
            if (auto* param = processor.apvts.getParameter (ID::band (b, s)))
            {
                const int cc = processor.midiLearn.getCCForParameter (param->getParameterIndex());
                learn.addItem (param->getName (40) + (cc >= 0 ? "  (CC " + String (cc) + ")" : String()), [this, param]
                {
                    processor.midiLearn.armLearn (param->getParameterIndex());
                });
            }

        m.addSectionHeader ("Band " + String (b + 1));
        m.addSubMenu ("Filter type", types);
        m.addSubMenu ("Slope", slopes, p.typeHasSlope());
        m.addSubMenu ("Stereo placement", stereo);
        m.addSeparator();
        m.addItem ("Dynamic EQ", p.typeHasGain(), p.dynamic, [this, b, p] { processor.setBandParam (b, ID::dynOn, p.dynamic ? 0.0f : 1.0f); });
        m.addItem ("Spectral Dynamics", p.typeHasGain(), p.spectral, [this, b, p]
        {
            processor.setBandParam (b, ID::spectral, p.spectral ? 0.0f : 1.0f);
            if (! p.spectral && ! p.dynamic) processor.setBandParam (b, ID::dynOn, 1.0f);
        });
        m.addItem ("Solo", true, p.solo, [this, b, p] { processor.setBandParam (b, ID::solo, p.solo ? 0.0f : 1.0f); });
        m.addItem ("Bypass", true, p.bypass, [this, b, p] { processor.setBandParam (b, ID::bypass, p.bypass ? 0.0f : 1.0f); });
        m.addItem ("Invert gain", p.typeHasGain(), false, [this, b, p] { processor.setBandParam (b, ID::gain, -p.gain); });
        m.addSeparator();
        m.addItem ("Copy band", [this, b] { SystemClipboard::copyTextToClipboard (processor.bandToString (b)); });
        m.addItem ("Paste band", SystemClipboard::getTextFromClipboard().contains ("UhudshaizerBand"),
                   false, [this, b] { processor.bandFromString (b, SystemClipboard::getTextFromClipboard()); });
        m.addSubMenu ("MIDI Learn", learn);
        m.addSeparator();
        m.addItem ("Delete band", [this, b] { processor.deleteBand (b); setSelectedBand (-1); });

        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }
}
