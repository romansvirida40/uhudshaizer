#include "EQGraph.h"
#include "../core/Profile.h"
#include "../core/CurveFitter.h"

namespace uhud::gui
{
   #if UHUD_PROFILE
    double graphProfile[10] {};
    int graphFullRepaints = 0, graphMeterRepaints = 0;
    #define UHUD_STAGE(i, stmt) { const double t0_ = juce::Time::getMillisecondCounterHiRes(); stmt; graphProfile[i] += juce::Time::getMillisecondCounterHiRes() - t0_; }
   #else
    #define UHUD_STAGE(i, stmt) { stmt; }
   #endif
    static constexpr float kSpecTop = 12.0f, kSpecBottom = -96.0f;
    static constexpr float kMeterTop = 6.0f, kMeterBottom = -36.0f;

    EQGraph::EQGraph (UhudshaizerAudioProcessor& p, RageRenderer& r) : processor (p), rage (r)
    {
        setWantsKeyboardFocus (true);
        setRepaintsOnMouseActivity (false);
        setOpaque (true);       // paints its whole area (from the cached static layer), so nothing below is redrawn

        for (auto* b : { &editButton, &sketchButton, &grabButton, &matchButton, &assistButton, &instancesButton, &freezeButton, &detectButton })
        {
            addAndMakeVisible (b);
            b->setColour (juce::TextButton::buttonColourId, Theme::bg1.withAlpha (0.85f));
        }
        // two segmented groups: tool (Edit/Sketch/Grab) and panels (Match/Assist/Instances)
        editButton.setConnectedEdges (juce::Button::ConnectedOnRight);
        sketchButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
        grabButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
        matchButton.setConnectedEdges (juce::Button::ConnectedOnRight);
        assistButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
        instancesButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
        editButton.setTooltip ("Edit: click / drag nodes, drag on empty space to select a group. Peaks of the spectrum can be grabbed directly");
        editButton.onClick = [this] { setTool (Tool::Normal); };
        assistButton.setTooltip ("Assist: resonance finder, unmasking against another instance, target profiles");
        assistButton.onClick = [this] { if (onToggleAssistPanel) onToggleAssistPanel(); };
        sketchButton.setTooltip ("EQ Sketch: draw a curve with the mouse, bands are created automatically");
        grabButton.setTooltip ("Spectrum Grab: click a detected peak to create a band and drag it");
        matchButton.setTooltip ("EQ Match: match the spectrum to a reference file or instance");
        instancesButton.setTooltip ("Instance list: other Uhudshaizer instances, overlays, collision detection");
        freezeButton.setTooltip ("Freeze the analyzer");
        detectButton.setTooltip ("Detect: listens to the sound, finds what is too loud or missing and suggests bands");
        detectButton.setColour (juce::TextButton::buttonColourId, Theme::purple.withAlpha (0.45f));
        detectButton.setColour (juce::TextButton::buttonOnColourId, Theme::purple);
        detectButton.onClick = [this] { if (onToggleDetectPanel) onToggleDetectPanel(); };


        freezeButton.setClickingTogglesState (true);
        sketchButton.onClick = [this] { setTool (Tool::Sketch); };
        grabButton.onClick   = [this] { setTool (Tool::Grab); };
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

        floating = std::make_unique<FloatingBandPanel> (processor);
        addChildComponent (*floating);
        floating->onDelete = [this] { deleteSelected(); };
        setTool (Tool::Normal);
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
        editButton.setToggleState (t == Tool::Normal, juce::dontSendNotification);
        sketchButton.setToggleState (t == Tool::Sketch, juce::dontSendNotification);
        grabButton.setToggleState (t == Tool::Grab, juce::dontSendNotification);
        setMouseCursor (t == Tool::Sketch ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

    void EQGraph::setSelectedBand (int b)
    {
        selected.fill (false);
        if (juce::isPositiveAndBelow (b, kNumBands)) selected[(size_t) b] = true;
        if (b == selectedBand) { repaint(); return; }
        selectedBand = b;
        if (onSelectionChanged) onSelectionChanged (b);
        repaint();
    }

    int EQGraph::countSelected() const noexcept
    {
        int n = 0;
        for (int b = 0; b < kNumBands; ++b) n += (selected[(size_t) b] && bands[(size_t) b].used) ? 1 : 0;
        return n;
    }

    void EQGraph::selectOnly (int b) { setSelectedBand (b); }

    void EQGraph::toggleSelected (int b)
    {
        if (! juce::isPositiveAndBelow (b, kNumBands)) return;
        selected[(size_t) b] = ! selected[(size_t) b];
        int primary = selected[(size_t) b] ? b : -1;
        if (primary < 0)
            for (int i = 0; i < kNumBands; ++i)
                if (selected[(size_t) i] && bands[(size_t) i].used) { primary = i; break; }
        if (primary != selectedBand)
        {
            selectedBand = primary;
            if (onSelectionChanged) onSelectionChanged (primary);
        }
        repaint();
    }

    void EQGraph::deleteSelected()
    {
        processor.undoManager.beginNewTransaction ("Delete bands");
        for (int b = 0; b < kNumBands; ++b)
            if (selected[(size_t) b] && bands[(size_t) b].used)
            {
                processor.setBandParam (b, ID::used, 0.0f);
                processor.setBandParam (b, ID::solo, 0.0f);
            }
        setSelectedBand (-1);
        hoverBand = -1;
    }

    UhudshaizerAudioProcessor* EQGraph::getOverlayProcessor() const
    {
        if (overlayInstance < 0) return nullptr;
        InstanceRegistry::Entry e;
        if (! processor.registry->getEntry (overlayInstance, e)) return nullptr;
        return dynamic_cast<UhudshaizerAudioProcessor*> (e.processor);
    }

    int EQGraph::hitTestOther (juce::Point<float> pos) const
    {
        if (! otherValid) return -1;
        for (int b = 0; b < kNumBands; ++b)
            if (otherBands[(size_t) b].used && nodePosition (otherBands[(size_t) b]).getDistanceFrom (pos) < 10.0f)
                return b;
        return -1;
    }

    void EQGraph::positionFloating()
    {
        if (floating == nullptr) return;
        const bool enabled = (bool) processor.uiSettings.getProperty ("floating", true);
        // hidden in Rage Mode: the photo sits on top of the EQ (the bottom panel still edits the band)
        const bool show = enabled && juce::isPositiveAndBelow (selectedBand, kNumBands) && bands[(size_t) selectedBand].used
                          && dragMode == DragMode::None && tool != Tool::Sketch && ! rage.isVisible();
        if (! show) { floating->setVisible (false); return; }

        floating->setBand (selectedBand);
        floating->setGroupSize (countSelected());

        // While the mouse is on the panel (turning a knob, typing, wheel) it must not follow the node:
        // otherwise the knob slides away under the cursor, the drag distance changes and the value runs off
        // together with the point. It catches up with the node once the mouse leaves the panel.
        if (floating->isVisible() && floating->getBand() == selectedBand
            && (floating->isMouseOverOrDragging (true) || floating->isMouseButtonDown (true)
                || floating->hasKeyboardFocus (true)))
            return;

        const auto node = nodePosition (bands[(size_t) selectedBand]);
        const int w = floating->idealWidth(), h = floating->idealHeight();
        float x = node.x - FloatingBandPanel::kMainWidth * 0.5f;
        float y = node.y + 22.0f;
        const bool above = y + h > plot.getBottom();
        if (above) y = node.y - 22.0f - h;
        floating->setGrowUp (above);
        x = juce::jlimit (plot.getX() + 4.0f, plot.getRight() - w - 4.0f, x);
        y = juce::jlimit (plot.getY() + 34.0f, plot.getBottom() - h - 2.0f, y);
        floating->setBounds (juce::roundToInt (x), juce::roundToInt (y), w, h);
        floating->setVisible (true);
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
        for (auto* b : { &editButton, &sketchButton, &grabButton })
            b->setBounds (tools.removeFromLeft (58));
        tools.removeFromLeft (10);
        detectButton.setBounds (tools.removeFromLeft (70));
        tools.removeFromLeft (10);
        for (auto* b : { &matchButton, &assistButton, &instancesButton })
            b->setBounds (tools.removeFromLeft (b == &instancesButton ? 78 : 60));
        tools.removeFromLeft (10);
        freezeButton.setBounds (tools.removeFromLeft (60));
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
    UHUD_PROF (1);
        bands = processor.readBandParams();
        for (int b = 0; b < kNumBands; ++b)
            dynGain[(size_t) b] = bands[(size_t) b].dynamic ? processor.getDynamicGainDb (b) : 0.0f;

        const auto mode = processor.getActiveProcessingMode();
        const double fs = processor.getCurrentSampleRate() * (mode == ProcessingMode::NaturalPhase ? 2.0 : 1.0);
        const bool analog = mode == ProcessingMode::LinearPhase;

        // only recompute the curves when something that shapes them changed
        std::vector<float> key;
        key.reserve (kNumBands * 15 + 12);
        key.insert (key.end(), { (float) fs, analog ? 1.0f : 0.0f, plot.getX(), plot.getY(), plot.getWidth(), plot.getHeight(), rangeDb, viewMinHz, viewMaxHz });
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto& p = bands[(size_t) b];
            if (! p.used) { key.push_back (-1.0f); continue; }
            key.insert (key.end(), { (float) (int) p.type, p.freq, p.gain, p.q, p.slopeDb, (float) (int) p.stereo,
                                     p.dynamic ? p.dynRange : 0.0f, p.bypass ? 1.0f : 0.0f, p.solo ? 1.0f : 0.0f,
                                     p.constantQ ? 1.0f : 0.0f, p.spectral ? 1.0f : 0.0f,
                                     std::round (dynGain[(size_t) b] * 10.0f) });     // 0.1 dB steps are invisible
        }
        const bool curvesChanged = key != bandKey;
        if (curvesChanged)
        {
            bandKey = std::move (key);
            curvesDirty = true;
            rebuildCurves (fs, analog);
            if (! detect.empty()) layoutDetectPills();
        }

        // other instance (Instance List): live bands + curve
        otherValid = false;
        otherCurve.clear();
        if (auto* other = getOverlayProcessor())
        {
            otherBands = other->readBandParams();
            otherValid = true;
            CurveCalculator oc;
            oc.build (otherBands, other->getCurrentSampleRate(), other->getActiveProcessingMode() == ProcessingMode::LinearPhase);
            const float stepO = 3.0f;
            for (float x = plot.getX(); x <= plot.getRight() + stepO; x += stepO)
            {
                const float y = juce::jlimit (plot.getY() - 20.0f, plot.getBottom() + 20.0f, gainToY ((float) oc.totalDb (xToFreq (x))));
                if (otherCurve.isEmpty()) otherCurve.startNewSubPath (x, y); else otherCurve.lineTo (x, y);
            }
        }

        positionFloating();

        // spectrum peaks: always grabbable (shown in Grab mode, or under the mouse in Edit mode)
        const auto frame = processor.analyzer.getFrameCounter();
        const bool newSpectrum = frame != lastAnalyzerFrame;
        lastAnalyzerFrame = frame;
        if (tool == Tool::Grab || (tool == Tool::Normal && mouseInside))
        {
            if (newSpectrum || peaks.empty())
                peaks = processor.analyzer.findPeaks (processor.analyzer.settings.showPost ? Analyzer::Post : Analyzer::Pre, 14);
        }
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

        // repaint only what changed: idle with no audio = no redraw at all
        const bool animating = rage.isVisible() || rage.getBurst() > 0.0f || otherValid || dragMode != DragMode::None;
        if (curvesChanged || newSpectrum || animating)
        {
            repaint();
           #if UHUD_PROFILE
            ++graphFullRepaints;
           #endif
        }
        else
        {
            const float now[4] { juce::jmax (-60.0f, meterL), juce::jmax (-60.0f, meterR), juce::jmax (-60.0f, meterHoldL), juce::jmax (-60.0f, meterHoldR) };
            bool meterMoved = false;
            for (int i = 0; i < 4; ++i) meterMoved = meterMoved || std::abs (now[i] - paintedMeter[i]) > 0.05f;
            if (meterMoved) repaint (meterArea.expanded (2.0f).toNearestInt());
           #if UHUD_PROFILE
            graphMeterRepaints += meterMoved ? 1 : 0;
           #endif
        }
        for (int i = 0; i < 4; ++i)
            paintedMeter[i] = juce::jmax (-60.0f, i == 0 ? meterL : i == 1 ? meterR : i == 2 ? meterHoldL : meterHoldR);
    }

    void EQGraph::rebuildCurves (double fs, bool analog)
    {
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
    }

    // ============================================================================================
    // painting
    void EQGraph::paint (juce::Graphics& g)
    {
        using namespace juce;
       #if UHUD_PROFILE
        const double tBg = juce::Time::getMillisecondCounterHiRes();
       #endif
        ensureStaticLayer();
        g.drawImageAt (staticLayer, 0, 0);
       #if UHUD_PROFILE
        graphProfile[8] += juce::Time::getMillisecondCounterHiRes() - tBg;
       #endif


        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (plot.toNearestInt());
            UHUD_STAGE (1, paintSpectrum (g));
            paintDetectRegions (g);
            UHUD_STAGE (2, paintOverlays (g));
            UHUD_STAGE (3, paintCurves (g));
            UHUD_STAGE (4, paintNodes (g));
            paintDetect (g);
            // Rage Mode: the photo sits ON TOP of the EQ (the EQ keeps working underneath and from the band panel)
            rage.paintPhoto (g, plot.withTrimmedBottom (rage.isActive() ? 76.0f : 0.0f).withTrimmedTop (4.0f));
        }

        UHUD_STAGE (6, if (! pianoArea.isEmpty()) paintPiano (g));
        UHUD_STAGE (7, paintMeter (g); paintInfo (g));

        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (plot.toNearestInt());
            rage.paintOverlay (g, plot, 1.0f);
            rage.paintCaption (g);
        }
    }

    void EQGraph::ensureStaticLayer()
    {
        std::vector<float> key { (float) getWidth(), (float) getHeight(), rangeDb, viewMinHz, viewMaxHz,
                                 plot.getX(), plot.getY(), plot.getWidth(), plot.getHeight(), meterArea.getY(), meterArea.getHeight() };
        if (staticLayer.isValid() && key == staticKey) return;
        staticKey = key;
        staticLayer = juce::Image (juce::Image::RGB, juce::jmax (1, getWidth()), juce::jmax (1, getHeight()), false);
        juce::Graphics g (staticLayer);
        using namespace juce;
        g.fillAll (Theme::bg0);
        auto bounds = getLocalBounds().toFloat();
        ColourGradient bg (Theme::bg1, 0, bounds.getY(), Colour (0xff0d0818), 0, bounds.getBottom(), false);
        g.setGradientFill (bg);
        g.fillRoundedRectangle (bounds.reduced (6.0f, 0.0f), 12.0f);
        g.setColour (Theme::border.withAlpha (0.6f));
        g.drawRoundedRectangle (bounds.reduced (6.0f, 0.0f), 12.0f, 1.0f);
        paintGrid (g);
        paintLabels (g);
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

        // paths are rebuilt once per analyzer frame, not on every repaint (mouse moves repaint too)
        std::vector<float> key { plot.getX(), plot.getY(), plot.getWidth(), plot.getHeight(), viewMinHz, viewMaxHz };
        if (an.getFrameCounter() != specPathsFrame || key != specPathsKey)
        {
            specPathsFrame = an.getFrameCounter();
            specPathsKey = key;
            specPreFill  = spectrumPath (an.getSpectrum (Analyzer::Pre), true);
            specPreLine  = spectrumPath (an.getSpectrum (Analyzer::Pre), false);
            specPostFill = spectrumPath (an.getSpectrum (Analyzer::Post), true);
            specPostLine = spectrumPath (an.getSpectrum (Analyzer::Post), false);
            specSideLine = spectrumPath (an.getSpectrum (Analyzer::Sidechain), false);
        }
        if (an.settings.showPre)
        {
            g.setColour (Theme::purpleDim.withAlpha (an.settings.showPost ? 0.28f : 0.4f));
            g.fillPath (specPreFill);
            g.setColour (Theme::purpleDim.withAlpha (0.5f));
            g.strokePath (specPreLine, PathStrokeType (1.0f));
        }
        if (an.settings.showPost)
        {
            ColourGradient grad (Theme::purple.withAlpha (0.45f), 0, plot.getY() + plot.getHeight() * 0.3f,
                                 Theme::purple.withAlpha (0.05f), 0, plot.getBottom(), false);
            g.setGradientFill (grad);
            g.fillPath (specPostFill);
            g.setColour (Theme::purpleHi.withAlpha (0.65f));
            g.strokePath (specPostLine, PathStrokeType (1.0f));
        }
        if (an.settings.showSidechain)
        {
            g.setColour (Colour (0xffffa040).withAlpha (0.8f));
            g.strokePath (specSideLine, PathStrokeType (1.2f));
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
        const auto area = plot.toNearestInt();
        if (curvesDirty || curveLayerSelected != selectedBand || ! curveLayer.isValid()
            || curveLayer.getWidth() != area.getWidth() || curveLayer.getHeight() != area.getHeight())
        {
            if (! curveLayer.isValid() || curveLayer.getWidth() != area.getWidth() || curveLayer.getHeight() != area.getHeight())
                curveLayer = Image (Image::ARGB, jmax (1, area.getWidth()), jmax (1, area.getHeight()), true);
            else
                curveLayer.clear (curveLayer.getBounds());
            Graphics cg (curveLayer);
            cg.addTransform (AffineTransform::translation ((float) -area.getX(), (float) -area.getY()));
            paintCurveLayer (cg);
            curvesDirty = false;
            curveLayerSelected = selectedBand;

            Rectangle<float> content = totalPath.getBounds();
            for (int b = 0; b < kNumBands; ++b)
            {
                if (! bandPaths[(size_t) b].isEmpty()) content = content.getUnion (bandFills[(size_t) b].getBounds());
                if (! rangePaths[(size_t) b].isEmpty()) content = content.getUnion (rangePaths[(size_t) b].getBounds());
            }
            curveContent = content.expanded (5.0f).getSmallestIntegerContainer().getIntersection (area);
        }
        if (! curveContent.isEmpty())
        {
            // copy only the rows that hold curves: most of the layer is transparent
            Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (curveContent);
            g.drawImageAt (curveLayer, area.getX(), area.getY());
        }

        if (dragMode == DragMode::Sketch && sketch.size() > 1)
        {
            Path s;
            s.startNewSubPath (sketch.front());
            for (auto& pt : sketch) s.lineTo (pt);
            g.setColour (Colour (0xffffe040));
            g.strokePath (s, PathStrokeType (2.5f, PathStrokeType::curved, PathStrokeType::rounded));
        }
    }

    void EQGraph::paintCurveLayer (juce::Graphics& g)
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
            const bool sel = b == selectedBand || selected[(size_t) b], hover = b == hoverBand;
            const float r = sel ? 9.0f : 7.5f;
            if (selected[(size_t) b] && countSelected() > 1)
            {
                g.setColour (Colours::white.withAlpha (0.5f));
                g.drawEllipse (pos.x - r - 5.0f, pos.y - r - 5.0f, (r + 5.0f) * 2.0f, (r + 5.0f) * 2.0f, 1.0f);
            }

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
            if (p.content == Content::Transient) tag = tag.isEmpty() ? "TR" : tag + " TR";
            if (p.content == Content::Sustain)   tag = tag.isEmpty() ? "SUS" : tag + " SUS";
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

        // other instance: its curve and hollow nodes (editable)
        if (otherValid)
        {
            const auto oc = Colour (0xff2fe0ea);
            Path dashed;
            const float dashes[] { 6.0f, 4.0f };
            PathStrokeType (1.6f).createDashedStroke (dashed, otherCurve, dashes, 2);
            g.setColour (oc.withAlpha (0.8f));
            g.fillPath (dashed);
            for (int b = 0; b < kNumBands; ++b)
            {
                const auto& p = otherBands[(size_t) b];
                if (! p.used) continue;
                const auto pos = nodePosition (p);
                g.setColour (Theme::bg0.withAlpha (0.8f));
                g.fillEllipse (pos.x - 7.0f, pos.y - 7.0f, 14.0f, 14.0f);
                g.setColour (oc);
                g.drawEllipse (pos.x - 7.0f, pos.y - 7.0f, 14.0f, 14.0f, 2.0f);
                g.setFont (Theme::font (9.0f, true));
                g.drawText (String (b + 1), Rectangle<float> (pos.x - 10.0f, pos.y - 6.0f, 20.0f, 12.0f), Justification::centred);
            }
        }

        // marquee
        if (dragMode == DragMode::Marquee && ! marquee.isEmpty())
        {
            g.setColour (Theme::purple.withAlpha (0.12f));
            g.fillRect (marquee);
            g.setColour (Theme::purpleHi.withAlpha (0.8f));
            g.drawRect (marquee, 1.0f);
        }

        // Spectrum Grab peaks
        // Assist: detected resonances
        for (auto& rz : resonances)
        {
            const float x = freqToX (rz.freq), y = specToY (rz.db);
            g.setColour (Theme::red.withAlpha (0.85f));
            g.drawEllipse (x - 6.0f, y - 6.0f, 12.0f, 12.0f, 1.6f);
            g.fillEllipse (x - 2.0f, y - 2.0f, 4.0f, 4.0f);
        }

        for (auto& pk : peaks)
        {
            const float x = freqToX (pk.freq), y = specToY (pk.db);
            const bool near = mousePos.getDistanceFrom ({ x, y }) < 14.0f;
            if (tool == Tool::Normal && (! near || hoverBand >= 0)) continue;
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
        hoverBand = hitTestNode (e.position);
        {
            const int pill = hoverBand < 0 ? getDetectPillAt (e.position) : -1;
            if (pill != detectHover)
            {
                detectHover = pill;
                setTooltip (pill >= 0 ? detect[(size_t) pill].hint + juce::String (juce::CharPointer_UTF8 (" \xe2\x80\x94 \xd0\xba\xd0\xbb\xd0\xb8\xd0\xba\xd0\xbd\xd0\xb8, \xd1\x87\xd1\x82\xd0\xbe\xd0\xb1\xd1\x8b \xd0\xbf\xd1\x80\xd0\xb8\xd0\xbc\xd0\xb5\xd0\xbd\xd0\xb8\xd1\x82\xd1\x8c")) : juce::String());
                if (onDetectHover) onDetectHover (pill);
            }
            if (pill >= 0) { setMouseCursor (juce::MouseCursor::PointingHandCursor); repaint(); return; }
        }
        const bool overNode = hoverBand >= 0 || hitTestOther (e.position) >= 0;
        setMouseCursor (overNode ? juce::MouseCursor::DraggingHandCursor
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
        float freq = f;
        // at the edges create cut filters at a frequency where they actually do something
        if (f < 40.0f)         { type = FilterType::HighPass; gain = 0.0f; freq = 40.0f; }
        else if (f > 16000.0f) { type = FilterType::LowPass;  gain = 0.0f; freq = 16000.0f; }
        const int b = processor.createBand (type, freq, gain, type == FilterType::Bell ? 1.0f : 0.7071f);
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
        movedSinceDown = false;
        altClickPending = false;
        const int hit = hitTestNode (e.position);

        if (hit < 0 && ! e.mods.isPopupMenu())
        {
            const int pill = getDetectPillAt (e.position);
            if (pill >= 0)
            {
                if (onDetectApply) onDetectApply (pill);
                return;
            }
        }

        if (e.mods.isPopupMenu())
        {
            if (hit >= 0)
            {
                if (! selected[(size_t) hit]) setSelectedBand (hit);
                showBandMenu (hit);
            }
            else
            {
                const float f = juce::jlimit (20.0f, 20000.0f, xToFreq (e.position.x));
                const String fs = f >= 1000.0f ? String (f / 1000.0f, 2) + " kHz" : String (f, 0) + " Hz";
                juce::PopupMenu m;
                m.addSectionHeader ("Add band at " + fs);
                m.addItem ("Low Cut (remove lows below " + fs + ")", [this, f]
                {
                    const int b = processor.createBand (FilterType::HighPass, f, 0.0f, 0.7071f);
                    if (b >= 0) { bands = processor.readBandParams(); setSelectedBand (b); }
                });
                m.addItem ("High Cut (remove highs above " + fs + ")", [this, f]
                {
                    const int b = processor.createBand (FilterType::LowPass, f, 0.0f, 0.7071f);
                    if (b >= 0) { bands = processor.readBandParams(); setSelectedBand (b); }
                });
                m.addItem ("Bell", [this, f] { const int b = processor.createBand (FilterType::Bell, f, 0.0f, 1.0f); if (b >= 0) { bands = processor.readBandParams(); setSelectedBand (b); } });
                m.addItem ("Low Shelf", [this, f] { const int b = processor.createBand (FilterType::LowShelf, f, 0.0f, 0.7071f); if (b >= 0) { bands = processor.readBandParams(); setSelectedBand (b); } });
                m.addItem ("High Shelf", [this, f] { const int b = processor.createBand (FilterType::HighShelf, f, 0.0f, 0.7071f); if (b >= 0) { bands = processor.readBandParams(); setSelectedBand (b); } });
                m.addItem ("Notch", [this, f] { const int b = processor.createBand (FilterType::Notch, f, 0.0f, 4.0f); if (b >= 0) { bands = processor.readBandParams(); setSelectedBand (b); } });
                m.addSeparator();
                m.addItem ("Select all bands", [this]
                {
                    for (int b = 0; b < kNumBands; ++b) selected[(size_t) b] = bands[(size_t) b].used;
                    for (int b = 0; b < kNumBands; ++b) if (selected[(size_t) b]) { selectedBand = b; if (onSelectionChanged) onSelectionChanged (b); break; }
                    repaint();
                });
                m.addItem ("Reset frequency zoom", [this] { viewMinHz = 20.0f; viewMaxHz = 20000.0f; refresh(); });
                for (float r : { 3.0f, 6.0f, 12.0f, 30.0f })
                    m.addItem (juce::String ((int) r) + " dB range", true, rangeDb == r, [this, r] { setRangeDb (r); });
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
            }
            return;
        }

        if (hit >= 0)
        {
            // Ctrl/Cmd+click: add / remove from the selection (groups)
            if (e.mods.isCommandDown() && ! e.mods.isAltDown())
            {
                toggleSelected (hit);
                return;
            }

            if (processor.midiLearn.isLearnModeEnabled())
                if (auto* p = processor.apvts.getParameter (ID::band (hit, ID::freq)))
                    processor.midiLearn.armLearn (p->getParameterIndex());

            if (! selected[(size_t) hit]) setSelectedBand (hit);
            else if (selectedBand != hit) { selectedBand = hit; if (onSelectionChanged) onSelectionChanged (hit); }

            dragBand = hit;
            dragStart = e.position;
            const auto& p = bands[(size_t) hit];
            dragStartFreq = p.freq; dragStartGain = p.gain; dragStartQ = p.q;
            for (int b = 0; b < kNumBands; ++b)
            {
                startFreq[(size_t) b] = bands[(size_t) b].freq;
                startGain[(size_t) b] = bands[(size_t) b].gain;
                startQ[(size_t) b] = bands[(size_t) b].q;
            }
            // Alt: drag = Q, click without moving = delete
            altClickPending = e.mods.isAltDown();
            dragMode = e.mods.isAltDown() ? DragMode::NodeQ : DragMode::Node;
            processor.undoManager.beginNewTransaction ("Edit bands");
            for (int b = 0; b < kNumBands; ++b)
                if (selected[(size_t) b] || b == hit) beginGestures (b);
            positionFloating();
            return;
        }

        // another instance's node (Instance List)
        if (const int other = hitTestOther (e.position); other >= 0)
        {
            otherDragBand = other;
            otherStartFreq = otherBands[(size_t) other].freq;
            otherStartGain = otherBands[(size_t) other].gain;
            dragStart = e.position;
            dragMode = DragMode::OtherNode;
            return;
        }

        if ((tool == Tool::Grab || tool == Tool::Normal) && ! e.mods.isCommandDown() && ! e.mods.isShiftDown())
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
                        startFreq[(size_t) b] = pk.freq; startGain[(size_t) b] = 0.0f; startQ[(size_t) b] = 4.0f;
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

        // empty area: start a selection rectangle
        if (plot.contains (e.position))
        {
            dragMode = DragMode::Marquee;
            marqueeStart = e.position;
            marquee = {};
            marqueeAdditive = e.mods.isShiftDown() || e.mods.isCommandDown();
            if (! marqueeAdditive) setSelectedBand (-1);
        }
    }

    void EQGraph::mouseDrag (const juce::MouseEvent& e)
    {
        mousePos = e.position;
        if (e.getDistanceFromDragStart() > 2) movedSinceDown = true;

        if (dragMode == DragMode::Sketch)
        {
            if (sketch.empty() || std::abs (e.position.x - sketch.back().x) >= 2.0f)
                sketch.push_back ({ juce::jlimit (plot.getX(), plot.getRight(), e.position.x),
                                    juce::jlimit (plot.getY(), plot.getBottom(), e.position.y) });
            repaint();
            return;
        }

        if (dragMode == DragMode::Marquee)
        {
            marquee = juce::Rectangle<float> (marqueeStart, e.position);
            if (! marqueeAdditive) selected.fill (false);
            int first = -1;
            for (int b = 0; b < kNumBands; ++b)
                if (bands[(size_t) b].used && marquee.contains (nodePosition (bands[(size_t) b])))
                {
                    selected[(size_t) b] = true;
                    if (first < 0) first = b;
                }
            if (first >= 0 && ! (juce::isPositiveAndBelow (selectedBand, kNumBands) && selected[(size_t) selectedBand]))
            {
                selectedBand = first;
                if (onSelectionChanged) onSelectionChanged (first);
            }
            repaint();
            return;
        }

        if (dragMode == DragMode::OtherNode)
        {
            if (auto* other = getOverlayProcessor())
            {
                const auto delta = (e.position - dragStart) * (e.mods.isShiftDown() ? 0.15f : 1.0f);
                const auto& p = otherBands[(size_t) otherDragBand];
                auto set = [other, this] (const char* suffix, float v)
                {
                    if (auto* prm = other->apvts.getParameter (ID::band (otherDragBand, suffix)))
                        prm->setValueNotifyingHost (prm->convertTo0to1 (v));
                };
                set (ID::freq, juce::jlimit (10.0f, 30000.0f, xToFreq (freqToX (otherStartFreq) + delta.x)));
                if (p.typeHasGain())
                    set (ID::gain, juce::jlimit (-30.0f, 30.0f, yToGain (gainToY (otherStartGain) + delta.y)));
                refresh();
            }
            return;
        }

        if (dragBand < 0 || dragMode == DragMode::None) return;
        if (movedSinceDown) altClickPending = false;

        const float speed = e.mods.isShiftDown() ? 0.15f : 1.0f;
        const auto delta = (e.position - dragStart) * speed;

        auto forEachSelected = [this] (auto&& fn)
        {
            for (int b = 0; b < kNumBands; ++b)
                if ((selected[(size_t) b] || b == dragBand) && bands[(size_t) b].used) fn (b);
        };

        if (dragMode == DragMode::NodeQ)
        {
            const float factor = std::exp2 (-delta.y / 60.0f);
            forEachSelected ([&] (int b) { setParam (b, ID::q, juce::jlimit (0.025f, 40.0f, startQ[(size_t) b] * factor)); });
        }
        else
        {
            // frequency: same ratio for the whole group; gain: same offset
            const float newF = juce::jlimit (10.0f, 30000.0f, xToFreq (freqToX (dragStartFreq) + delta.x));
            const float ratio = newF / juce::jmax (1.0f, dragStartFreq);
            float g = juce::jlimit (-30.0f, 30.0f, yToGain (gainToY (dragStartGain) + delta.y));
            if (std::abs (g) < 0.15f * rangeDb / 12.0f && ! e.mods.isShiftDown()) g = 0.0f;
            const float gainOffset = g - dragStartGain;

            forEachSelected ([&] (int b)
            {
                setParam (b, ID::freq, juce::jlimit (10.0f, 30000.0f, startFreq[(size_t) b] * ratio));
                // cut / notch / band pass filters only move horizontally (Q: wheel or Alt+drag)
                if (bands[(size_t) b].typeHasGain())
                    setParam (b, ID::gain, juce::jlimit (-30.0f, 30.0f, startGain[(size_t) b] + gainOffset));
            });
        }
        refresh();
    }

    void EQGraph::mouseUp (const juce::MouseEvent&)
    {
        if (dragMode == DragMode::Sketch)
            finishSketch();

        if (dragBand >= 0)
        {
            for (int b = 0; b < kNumBands; ++b)
                if (selected[(size_t) b] || b == dragBand) endGestures (b);
            if (altClickPending && ! movedSinceDown)
            {
                const int victim = dragBand;
                dragBand = -1;
                dragMode = DragMode::None;
                if (countSelected() > 1 && selected[(size_t) victim]) deleteSelected();
                else
                {
                    processor.deleteBand (victim);
                    if (selectedBand == victim) setSelectedBand (-1);
                }
                hoverBand = -1;
                altClickPending = false;
                return;
            }
        }
        dragBand = -1;
        otherDragBand = -1;
        dragMode = DragMode::None;
        marquee = {};
        positionFloating();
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
        if (const int other = hitTestOther (e.position); other >= 0 && hitTestNode (e.position) < 0)
        {
            if (auto* op = getOverlayProcessor())
                op->setBandParam (other, ID::bypass, otherBands[(size_t) other].bypass ? 0.0f : 1.0f);
            return;
        }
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
            const float factor = std::exp2 (dir * (e.mods.isShiftDown() ? 0.4f : 1.6f));
            const bool group = selected[(size_t) b] && countSelected() > 1;
            for (int i = 0; i < kNumBands; ++i)
            {
                if (! (i == b || (group && selected[(size_t) i])) || ! bands[(size_t) i].used) continue;
                if (auto* p = processor.apvts.getParameter (ID::band (i, ID::q)))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (0.025f, 40.0f, bands[(size_t) i].q * factor)));
                    p->endChangeGesture();
                }
            }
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
        if ((k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) && (selectedBand >= 0 || countSelected() > 0))
        {
            deleteSelected();
            return true;
        }
        if (k == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
        {
            for (int b = 0; b < kNumBands; ++b) selected[(size_t) b] = bands[(size_t) b].used;
            repaint();
            return true;
        }
        if (k == juce::KeyPress::escapeKey) { setTool (Tool::Normal); setSelectedBand (-1); return true; }

        const bool fine = k.getModifiers().isShiftDown();
        if (k.getKeyCode() == juce::KeyPress::leftKey)  { nudgeSelection (fine ? -0.25f : -1.0f, 0.0f); return true; }
        if (k.getKeyCode() == juce::KeyPress::rightKey) { nudgeSelection (fine ? 0.25f : 1.0f, 0.0f); return true; }
        if (k.getKeyCode() == juce::KeyPress::upKey)    { nudgeSelection (0.0f, fine ? 0.1f : 0.5f); return true; }
        if (k.getKeyCode() == juce::KeyPress::downKey)  { nudgeSelection (0.0f, fine ? -0.1f : -0.5f); return true; }

        if (k.getKeyCode() == juce::KeyPress::tabKey)
        {
            // next / previous band by frequency
            std::vector<int> order;
            for (int b = 0; b < kNumBands; ++b) if (bands[(size_t) b].used) order.push_back (b);
            if (order.empty()) return true;
            std::sort (order.begin(), order.end(), [this] (int a, int b) { return bands[(size_t) a].freq < bands[(size_t) b].freq; });
            auto it = std::find (order.begin(), order.end(), selectedBand);
            int idx = it == order.end() ? -1 : (int) (it - order.begin());
            idx = fine ? (idx <= 0 ? (int) order.size() - 1 : idx - 1) : (idx + 1) % (int) order.size();
            setSelectedBand (order[(size_t) idx]);
            return true;
        }
        if (k == juce::KeyPress ('d', juce::ModifierKeys::commandModifier, 0) && selectedBand >= 0)
        {
            const int nb = processor.duplicateBand (selectedBand);
            if (nb >= 0) { bands = processor.readBandParams(); setSelectedBand (nb); }
            return true;
        }
        if (k == juce::KeyPress ('c', juce::ModifierKeys::commandModifier, 0) && selectedBand >= 0)
        {
            juce::SystemClipboard::copyTextToClipboard (processor.bandToString (selectedBand));
            return true;
        }
        if (k == juce::KeyPress ('v', juce::ModifierKeys::commandModifier, 0))
        {
            const auto text = juce::SystemClipboard::getTextFromClipboard();
            const int target = processor.findFreeBand();
            if (target >= 0 && processor.bandFromString (target, text)) { bands = processor.readBandParams(); setSelectedBand (target); }
            return true;
        }
        return false;
    }

    void EQGraph::setPanelButtonStates (bool match, bool assist, bool instances, bool detect)
    {
        detectButton.setToggleState (detect, juce::dontSendNotification);
        matchButton.setToggleState (match, juce::dontSendNotification);
        assistButton.setToggleState (assist, juce::dontSendNotification);
        instancesButton.setToggleState (instances, juce::dontSendNotification);
    }

    void EQGraph::nudgeSelection (float semitones, float gainDb)
    {
        processor.undoManager.beginNewTransaction ("Nudge bands");
        for (int b = 0; b < kNumBands; ++b)
        {
            if (! isSelected (b) || ! bands[(size_t) b].used) continue;
            const auto& p = bands[(size_t) b];
            if (semitones != 0.0f)
                processor.setBandParam (b, ID::freq, juce::jlimit (10.0f, 30000.0f, p.freq * std::exp2 (semitones / 12.0f)));
            if (gainDb != 0.0f)
            {
                if (p.typeHasGain()) processor.setBandParam (b, ID::gain, juce::jlimit (-30.0f, 30.0f, p.gain + gainDb));
                else                 processor.setBandParam (b, ID::q, juce::jlimit (0.1f, 40.0f, p.q * std::exp2 (gainDb)));
            }
        }
        refresh();
    }

    void EQGraph::showBandMenu (int b)
    {
        using namespace juce;
        const auto p = bands[(size_t) b];
        PopupMenu m, types, slopes, stereo, learn;
        for (int i = 0; i < kNumFilterTypes; ++i)
            types.addItem (filterTypeNames()[i], true, (int) p.type == i, [this, b, i] { processor.setBandParam (b, ID::type, (float) i); });
        for (auto db : slopePresetsDb())
            slopes.addItem (String ((int) db) + " dB/oct", p.typeHasSlope(), std::abs (p.slopeDb - db) < 0.5f,
                            [this, b, db] { processor.setBandParam (b, ID::slope, db); });
        PopupMenu content;
        for (int i = 0; i < 3; ++i)
            content.addItem (contentNames()[i], true, (int) p.content == i, [this, b, i] { processor.setBandParam (b, ID::content, (float) i); });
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
        m.addSubMenu ("Process: All / Transient / Sustain", content);
        m.addSeparator();
        m.addItem ("Dynamic EQ", p.typeHasGain(), p.dynamic, [this, b, p] { processor.setBandParam (b, ID::dynOn, p.dynamic ? 0.0f : 1.0f); });
        m.addItem ("Spectral Dynamics", p.typeHasGain(), p.spectral, [this, b, p]
        {
            processor.setBandParam (b, ID::spectral, p.spectral ? 0.0f : 1.0f);
            if (! p.spectral && ! p.dynamic) processor.setBandParam (b, ID::dynOn, 1.0f);
        });
        m.addItem ("External sidechain triggers dynamics", p.typeHasGain(), p.extSidechain, [this, b, p]
        {
            processor.setBandParam (b, ID::sidechain, p.extSidechain ? 0.0f : 1.0f);
            if (! p.extSidechain && ! p.dynamic) processor.setBandParam (b, ID::dynOn, 1.0f);
        });
        m.addItem ("Solo", true, p.solo, [this, b, p] { processor.setBandParam (b, ID::solo, p.solo ? 0.0f : 1.0f); });
        m.addItem ("Bypass", true, p.bypass, [this, b, p] { processor.setBandParam (b, ID::bypass, p.bypass ? 0.0f : 1.0f); });
        m.addItem ("Invert gain", p.typeHasGain(), false, [this, b, p] { processor.setBandParam (b, ID::gain, -p.gain); });
        m.addSeparator();
        m.addItem ("Snap to nearest note (" + noteName (p.freq).upToFirstOccurrenceOf (" ", false, false) + ")", [this, b, p]
        {
            const float midi = std::round (69.0f + 12.0f * std::log2 (p.freq / 440.0f));
            processor.setBandParam (b, ID::freq, 440.0f * std::exp2 ((midi - 69.0f) / 12.0f));
        });
        m.addItem ("Duplicate band (Ctrl+D)", [this, b] { const int nb = processor.duplicateBand (b); if (nb >= 0) setSelectedBand (nb); });
        m.addItem ("Sort all bands by frequency", [this] { processor.sortBandsByFrequency(); setSelectedBand (-1); });
        {
            PopupMenu send;
            for (auto& e : processor.registry->getOthers (processor.getInstanceId()))
                if (auto* other = dynamic_cast<UhudshaizerAudioProcessor*> (e.processor))
                    send.addItem (e.name, [this, b, other]
                    {
                        const int slot = other->findFreeBand();
                        if (slot >= 0) other->bandFromString (slot, processor.bandToString (b));
                    });
            m.addSubMenu ("Copy band to instance", send, send.getNumItems() > 0);
        }
        m.addItem ("Copy band", [this, b] { SystemClipboard::copyTextToClipboard (processor.bandToString (b)); });
        m.addItem ("Paste band", SystemClipboard::getTextFromClipboard().contains ("UhudshaizerBand"),
                   false, [this, b] { processor.bandFromString (b, SystemClipboard::getTextFromClipboard()); });
        m.addSubMenu ("MIDI Learn", learn);
        m.addSeparator();
        if (countSelected() > 1 && selected[(size_t) b])
            m.addItem ("Delete " + String (countSelected()) + " selected bands", [this] { deleteSelected(); });
        else
            m.addItem ("Delete band", [this, b] { processor.deleteBand (b); setSelectedBand (-1); });

        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    // ============================================================================================
    // DETECT overlay
    void EQGraph::setDetectSuggestions (std::vector<Detect::Suggestion> list, int highlighted)
    {
        detect = std::move (list);
        detectHighlight = highlighted;
        std::array<BandParams, kNumBands> sb {};
        for (size_t i = 0; i < detect.size() && i < sb.size(); ++i)
        {
            sb[i] = detect[i].band;
            sb[i].dynamic = false;           // the preview shows the static part; resonance cuts drawn at full depth
            if (detect[i].kind == Detect::Kind::Resonance || detect[i].kind == Detect::Kind::Dynamic) sb[i].gain = detect[i].band.dynRange;
        }
        detectCalc.build (sb, processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 44100.0, false);
        if (detect.empty()) detectHover = -1;
        layoutDetectPills();
        repaint();
    }

    int EQGraph::getDetectPillAt (juce::Point<float> p) const
    {
        for (int i = (int) detectPills.size() - 1; i >= 0; --i)
            if (detectPills[(size_t) i].contains (p)) return i;
        return -1;
    }

    static float detectAnchorHz (const Detect::Suggestion& s)
    {
        return s.kind == Detect::Kind::Rumble ? juce::jmax (22.0f, s.band.freq * 0.75f) : s.freq;
    }

    void EQGraph::layoutDetectPills()
    {
        detectPills.clear();
        if (plot.isEmpty()) return;
        juce::Font f (Theme::font (12.0f, true));
        for (auto& s : detect)
        {
            const float hz = detectAnchorHz (s);
            const float db = (float) (staticCalc.totalDb (hz) + detectCalc.totalDb (hz));
            juce::String label = s.name;
            const float w = juce::GlyphArrangement::getStringWidth (f, label) + 30.0f;
            const float x = juce::jlimit (plot.getX() + 2.0f, plot.getRight() - w - 2.0f, freqToX (hz) - w * 0.5f);
            float y = s.isCut() ? gainToY (juce::jmax (db, -rangeDb)) + 14.0f : gainToY (juce::jmin (db, rangeDb)) - 36.0f;
            y = juce::jlimit (plot.getY() + 40.0f, plot.getBottom() - 60.0f, y);
            juce::Rectangle<float> r (x, y, w, 22.0f);
            for (int guard = 0; guard < 8; ++guard)       // keep labels from piling up on each other
            {
                bool clash = false;
                for (auto& o : detectPills) clash = clash || o.expanded (2.0f).intersects (r);
                if (! clash) break;
                r = r.translated (0.0f, s.isCut() ? 24.0f : -24.0f);
            }
            detectPills.push_back (r);
        }
    }

    void EQGraph::paintDetectRegions (juce::Graphics& g)
    {
        using namespace juce;
        const Colour boost (0xff4fd8ff);
        for (int i = 0; i < (int) detect.size(); ++i)
        {
            const auto& s = detect[(size_t) i];
            const bool hi = i == detectHighlight || i == detectHover;
            const auto col = s.isCut() ? Theme::red : boost;
            const float x0 = freqToX (s.loHz), x1 = juce::jmax (x0 + 3.0f, freqToX (s.hiHz));
            Rectangle<float> r (x0, plot.getY(), x1 - x0, plot.getHeight());
            g.setGradientFill (ColourGradient (col.withAlpha (0.0f), 0, plot.getY(),
                                               col.withAlpha (hi ? 0.26f : 0.11f), 0, plot.getBottom(), false));
            g.fillRect (r);
            if (hi)
            {
                g.setColour (col.withAlpha (0.5f));
                g.drawVerticalLine ((int) x0, plot.getY(), plot.getBottom());
                g.drawVerticalLine ((int) x1, plot.getY(), plot.getBottom());
            }
        }
    }

    void EQGraph::paintDetect (juce::Graphics& g)
    {
        using namespace juce;
        if (detect.empty()) return;
        if (detectPills.size() != detect.size()) layoutDetectPills();
        const Colour boost (0xff4fd8ff);

        // the EQ as it would be after applying every suggestion
        Path ghost;
        for (float x = plot.getX(); x <= plot.getRight(); x += 2.0f)
        {
            const float hz = xToFreq (x);
            const float db = (float) (staticCalc.totalDb (hz) + detectCalc.totalDb (hz));
            const float y = juce::jlimit (plot.getY() - 4.0f, plot.getBottom() + 4.0f, gainToY (db));
            if (ghost.isEmpty()) ghost.startNewSubPath (x, y); else ghost.lineTo (x, y);
        }
        Path dashed;
        const float dashes[] { 6.0f, 4.0f };
        PathStrokeType (1.6f).createDashedStroke (dashed, ghost, dashes, 2);
        g.setColour (Colours::white.withAlpha (0.75f));
        g.fillPath (dashed);

        for (int i = 0; i < (int) detect.size(); ++i)
        {
            const auto& s = detect[(size_t) i];
            const auto r = detectPills[(size_t) i];
            const bool hi = i == detectHighlight || i == detectHover;
            const auto col = s.isCut() ? Theme::redHi : boost;

            // thin leader from the label to the problem frequency on the preview curve
            const float hz = detectAnchorHz (s);
            const float ax = freqToX (hz);
            const float ay = gainToY ((float) (staticCalc.totalDb (hz) + detectCalc.totalDb (hz)));
            g.setColour (col.withAlpha (0.55f));
            g.drawLine (juce::jlimit (r.getX() + 6.0f, r.getRight() - 6.0f, ax), s.isCut() ? r.getY() : r.getBottom(), ax, ay, 1.0f);
            g.fillEllipse (ax - 3.0f, ay - 3.0f, 6.0f, 6.0f);

            g.setColour (Theme::bg0.withAlpha (hi ? 0.98f : 0.86f));
            g.fillRoundedRectangle (r, 11.0f);
            g.setColour (col.withAlpha (hi ? 1.0f : 0.7f));
            g.drawRoundedRectangle (r.reduced (0.5f), 11.0f, hi ? 1.6f : 1.0f);

            const float cx = r.getX() + 13.0f, cy = r.getCentreY();
            Path tri;
            if (s.isCut()) tri.addTriangle (cx - 4.5f, cy - 3.5f, cx + 4.5f, cy - 3.5f, cx, cy + 4.5f);
            else           tri.addTriangle (cx - 4.5f, cy + 3.5f, cx + 4.5f, cy + 3.5f, cx, cy - 4.5f);
            g.fillPath (tri);
            g.setColour (Theme::text);
            g.setFont (Theme::font (12.0f, true));
            g.drawText (s.name, r.withTrimmedLeft (24.0f).withTrimmedRight (6.0f), Justification::centredLeft);
        }
    }
}
