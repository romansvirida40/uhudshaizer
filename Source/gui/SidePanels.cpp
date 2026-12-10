#include "SidePanels.h"
#include "../core/Assist.h"

namespace uhud::gui
{
    FloatingPanel::FloatingPanel (const juce::String& t) : title (t)
    {
        addAndMakeVisible (closeButton);
        closeButton.onClick = [this] { setVisible (false); if (onClose) onClose(); };
    }

    void FloatingPanel::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (Theme::panel.withAlpha (0.97f));
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (Theme::purple.withAlpha (0.6f));
        g.drawRoundedRectangle (r, 12.0f, 1.2f);
        g.setColour (Theme::text);
        g.setFont (Theme::font (15.0f, true));
        g.drawText (title, getLocalBounds().reduced (14, 10).removeFromTop (22), juce::Justification::centredLeft);
    }

    void FloatingPanel::mouseDown (const juce::MouseEvent& e)
    {
        // drag the panel by its title bar so it never has to cover the part of the graph you need
        draggingTitle = e.y < 36;
        if (draggingTitle)
        {
            constrainer.setMinimumOnscreenAmounts (40, 80, 40, 80);
            dragger.startDraggingComponent (this, e);
        }
    }

    void FloatingPanel::mouseDrag (const juce::MouseEvent& e)
    {
        if (draggingTitle) dragger.dragComponent (this, e, &constrainer);
    }

    // ============================================================================================
    MatchPanel::MatchPanel (UhudshaizerAudioProcessor& p) : FloatingPanel ("EQ MATCH"), processor (p)
    {
        for (auto* b : { &captureButton, &loadButton, &applyButton })
            addAndMakeVisible (b);
        addAndMakeVisible (instanceBox);
        addAndMakeVisible (smoothingBox);
        captureButton.setClickingTogglesState (true);
        applyButton.setColour (juce::TextButton::buttonColourId, Theme::purple.withAlpha (0.35f));

        captureButton.onClick = [this]
        {
            auto& an = processor.analyzer;
            if (captureButton.getToggleState()) { an.startAveraging(); captureButton.setButtonText ("Stop capture"); }
            else                                { an.stopAveraging();  captureButton.setButtonText ("Start capture"); }
        };

        loadButton.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Reference audio", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                           "*.wav;*.aiff;*.aif;*.flac;*.ogg;*.mp3");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      const auto f = fc.getResult();
                                      if (f.existsAsFile())
                                      {
                                          status = "Analysing " + f.getFileName() + "...";
                                          processor.eqMatch.loadReferenceFile (f);
                                          repaint();
                                      }
                                  });
        };
        processor.eqMatch.onReferenceReady = [safe = juce::Component::SafePointer<MatchPanel> (this)]
        {
            if (safe == nullptr) return;
            auto& m = safe->processor.eqMatch;
            safe->status = m.lastError.isNotEmpty() ? "Error: " + m.lastError : "Reference: " + m.getReferenceName();
            safe->repaint();
        };

        instanceBox.setTextWhenNothingSelected ("Reference from instance...");
        instanceBox.onChange = [this]
        {
            const int idx = instanceBox.getSelectedItemIndex();
            if (! juce::isPositiveAndBelow (idx, (int) instanceIds.size())) return;
            InstanceRegistry::Entry e;
            if (processor.registry->getEntry (instanceIds[(size_t) idx], e) && ! e.spectrum.empty())
            {
                processor.eqMatch.setReferenceSpectrum (e.spectrum, e.name);
                status = "Reference: " + e.name;
                repaint();
            }
        };

        smoothingBox.addItemList ({ "Smoothing 1/1 oct", "Smoothing 1/3 oct", "Smoothing 1/6 oct" }, 1);
        smoothingBox.setSelectedItemIndex (1, juce::dontSendNotification);
        smoothingBox.onChange = [this]
        {
            static const float s[] { 1.0f, 1.0f / 3.0f, 1.0f / 6.0f };
            processor.eqMatch.smoothingOctaves = s[juce::jlimit (0, 2, smoothingBox.getSelectedItemIndex())];
        };

        for (auto* s : { &amount, &bandCount })
        {
            s->setSliderStyle (juce::Slider::LinearHorizontal);
            s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 20);
            addAndMakeVisible (s);
        }
        amount.setRange (0.0, 100.0, 1.0);
        amount.setValue (processor.eqMatch.amountPercent, juce::dontSendNotification);
        amount.setTextValueSuffix (" %");
        amount.onValueChange = [this] { processor.eqMatch.amountPercent = (float) amount.getValue(); };
        bandCount.setRange (1.0, 24.0, 1.0);
        bandCount.setValue (processor.eqMatch.maxBands, juce::dontSendNotification);
        bandCount.setTextValueSuffix (" bands");
        bandCount.onValueChange = [this] { processor.eqMatch.maxBands = (int) bandCount.getValue(); };

        applyButton.onClick = [this]
        {
            auto bands = processor.eqMatch.computeBands();
            if (bands.empty()) { status = "Need a captured signal and a reference"; repaint(); return; }
            processor.applyBands (bands, true);
            status = "Created " + juce::String ((int) bands.size()) + " bands";
            repaint();
        };
        status = "1) capture the current signal  2) choose a reference";
    }

    MatchPanel::~MatchPanel()
    {
        processor.eqMatch.onReferenceReady = nullptr;
        processor.analyzer.stopAveraging();
    }

    void MatchPanel::visibilityChanged()
    {
        if (isVisible()) { refreshInstances(); startTimerHz (10); }
        else stopTimer();
    }

    void MatchPanel::refreshInstances()
    {
        instanceBox.clear (juce::dontSendNotification);
        instanceIds.clear();
        int i = 1;
        for (auto& e : processor.registry->getOthers (processor.getInstanceId()))
        {
            instanceBox.addItem (e.name, i++);
            instanceIds.push_back (e.id);
        }
    }

    void MatchPanel::timerCallback()
    {
        auto& an = processor.analyzer;
        if (an.isAveraging() && an.getAverageFrames (Analyzer::Pre) > 0)
        {
            processor.eqMatch.setCurrentSpectrum (an.getAverage (Analyzer::Pre));
            repaint();
        }
        if (processor.eqMatch.isLoading()) repaint();
    }

    void MatchPanel::paint (juce::Graphics& g)
    {
        FloatingPanel::paint (g);
        auto r = content();
        g.setFont (Theme::font (12.0f));
        g.setColour (Theme::textDim);
        const auto frames = processor.analyzer.getAverageFrames (Analyzer::Pre);
        g.drawText ("Captured: " + juce::String (frames / 30.0, 1) + " s", r.withTrimmedTop (34).removeFromTop (16), juce::Justification::centredRight);
        g.setColour (Theme::purpleHi);
        g.drawFittedText (status, r.removeFromBottom (32), juce::Justification::centredLeft, 2);
        g.setColour (Theme::textDim);
        g.drawText ("green = current, orange = reference, yellow = match curve",
                    r.removeFromBottom (48).removeFromTop (16), juce::Justification::centredLeft);
    }

    void MatchPanel::resized()
    {
        layoutClose();
        auto r = content();
        captureButton.setBounds (r.removeFromTop (30).withWidth (140));
        r.removeFromTop (22);
        loadButton.setBounds (r.removeFromTop (30));
        r.removeFromTop (6);
        instanceBox.setBounds (r.removeFromTop (28));
        r.removeFromTop (10);
        amount.setBounds (r.removeFromTop (24));
        r.removeFromTop (4);
        bandCount.setBounds (r.removeFromTop (24));
        r.removeFromTop (6);
        smoothingBox.setBounds (r.removeFromTop (26));
        r.removeFromTop (10);
        applyButton.setBounds (r.removeFromTop (32));
    }

    // ============================================================================================
    InstancePanel::InstancePanel (UhudshaizerAudioProcessor& p) : FloatingPanel ("INSTANCE LIST"), processor (p)
    {
        addAndMakeVisible (collisionToggle);
        collisionToggle.setToggleState ((bool) processor.uiSettings.getProperty ("collision", false), juce::dontSendNotification);
        collisionToggle.onClick = [this] { processor.uiSettings.setProperty ("collision", collisionToggle.getToggleState(), nullptr); };

        addAndMakeVisible (search);
        search.setTextToShowWhenEmpty ("Search instances...", Theme::textDim);
        search.setFont (Theme::font (13.0f));
        search.onTextChange = [this] { rebuild(); };
    }

    InstancePanel::~InstancePanel() = default;

    void InstancePanel::visibilityChanged()
    {
        if (isVisible()) { rebuild(); startTimerHz (5); }
        else stopTimer();
    }

    void InstancePanel::timerCallback()
    {
        const auto others = processor.registry->getOthers (processor.getInstanceId());
        std::vector<int> ids;
        for (auto& e : others) ids.push_back (e.id);
        std::vector<int> shown;
        for (auto& e : entries) shown.push_back (e.id);

        // names / membership changed -> rebuild; otherwise only refresh the live thumbnails
        bool same = true;
        const auto filter = search.getText().trim().toLowerCase();
        size_t visible = 0;
        for (auto& e : others)
            if (filter.isEmpty() || e.name.toLowerCase().contains (filter)) ++visible;
        same = visible == entries.size();
        for (size_t i = 0; same && i < entries.size(); ++i)
        {
            const auto it = std::find_if (others.begin(), others.end(), [&] (auto& o) { return o.id == entries[i].id; });
            same = it != others.end() && it->name == entries[i].name;
            if (same) entries[i] = *it;
        }
        if (! same) rebuild();
        else repaint();
    }

    void InstancePanel::rebuild()
    {
        rows.clear();
        entries.clear();
        const auto filter = search.getText().trim().toLowerCase();
        for (auto& e : processor.registry->getOthers (processor.getInstanceId()))
            if (filter.isEmpty() || e.name.toLowerCase().contains (filter))
                entries.push_back (e);

        for (auto& e : entries)
        {
            Row r;
            r.id = e.id;
            const int id = e.id;
            r.show = std::make_unique<juce::TextButton> ("Show");
            r.pull = std::make_unique<juce::TextButton> ("Pull");
            r.push = std::make_unique<juce::TextButton> ("Push");
            r.ref  = std::make_unique<juce::TextButton> ("Ref");
            r.show->setClickingTogglesState (true);
            r.show->setToggleState (id == overlayId, juce::dontSendNotification);
            r.show->setTooltip ("Show its spectrum, curve and bands on this graph. Its bands can be dragged here");
            r.pull->setTooltip ("Copy all bands from " + e.name + " into this instance");
            r.push->setTooltip ("Copy all bands of this instance to " + e.name);
            r.ref->setTooltip ("Use " + e.name + " as EQ Match reference");

            auto* showBtn = r.show.get();
            r.show->onClick = [this, id, showBtn]
            {
                overlayId = showBtn->getToggleState() ? id : -1;
                for (auto& other : rows) if (other.show.get() != showBtn) other.show->setToggleState (false, juce::dontSendNotification);
                if (onOverlayChanged) onOverlayChanged (overlayId);
            };
            auto otherProcessor = [this, id]() -> UhudshaizerAudioProcessor*
            {
                InstanceRegistry::Entry entry;
                return processor.registry->getEntry (id, entry) ? dynamic_cast<UhudshaizerAudioProcessor*> (entry.processor) : nullptr;
            };
            r.pull->onClick = [this, otherProcessor]
            {
                if (auto* o = otherProcessor()) { o->copyAllBandsTo (processor); status = "Bands pulled from " + o->getInstanceName(); repaint(); }
            };
            r.push->onClick = [this, otherProcessor]
            {
                if (auto* o = otherProcessor()) { processor.copyAllBandsTo (*o); status = "Bands pushed to " + o->getInstanceName(); repaint(); }
            };
            r.ref->onClick = [this, id]
            {
                InstanceRegistry::Entry entry;
                if (processor.registry->getEntry (id, entry) && ! entry.spectrum.empty())
                {
                    processor.eqMatch.setReferenceSpectrum (entry.spectrum, entry.name);
                    status = entry.name + " is the EQ Match reference";
                    repaint();
                }
            };
            for (auto* b : { r.show.get(), r.pull.get(), r.push.get(), r.ref.get() })
                addAndMakeVisible (b);
            rows.push_back (std::move (r));
        }
        if (overlayId >= 0 && std::none_of (entries.begin(), entries.end(), [this] (auto& e) { return e.id == overlayId; })
            && search.getText().isEmpty())
        {
            overlayId = -1;
            if (onOverlayChanged) onOverlayChanged (-1);
        }
        resized();
        repaint();
    }

    void InstancePanel::paintThumb (juce::Graphics& g, juce::Rectangle<float> r, const InstanceRegistry::Entry& e) const
    {
        using namespace juce;
        g.setColour (Theme::bg0);
        g.fillRoundedRectangle (r, 4.0f);
        const int n = (int) e.spectrum.size();
        if (n > 1)
        {
            Path spec;
            for (int i = 0; i < n; i += 4)
            {
                const float x = r.getX() + r.getWidth() * (float) i / (float) (n - 1);
                const float y = jmap (jlimit (-100.0f, 0.0f, e.spectrum[(size_t) i]), -100.0f, 0.0f, r.getBottom(), r.getY());
                if (i == 0) spec.startNewSubPath (x, y); else spec.lineTo (x, y);
            }
            g.setColour (Theme::purple.withAlpha (0.6f));
            g.strokePath (spec, PathStrokeType (1.0f));
        }
        const int m = (int) e.eqCurve.size();
        if (m > 1)
        {
            Path curve;
            for (int i = 0; i < m; i += 4)
            {
                const float x = r.getX() + r.getWidth() * (float) i / (float) (m - 1);
                const float y = jlimit (r.getY(), r.getBottom(), r.getCentreY() - e.eqCurve[(size_t) i] / 18.0f * r.getHeight() * 0.5f);
                if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
            }
            g.setColour (Colour (0xffe8dcff));
            g.strokePath (curve, PathStrokeType (1.3f));
        }
        g.setColour (Theme::border);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }

    void InstancePanel::paint (juce::Graphics& g)
    {
        FloatingPanel::paint (g);
        g.setFont (Theme::font (12.0f));
        g.setColour (Theme::textDim);
        auto r = content();
        g.drawText ("This instance: " + processor.getInstanceName(), r.removeFromTop (18), juce::Justification::centredLeft);
        if (entries.empty())
            g.drawFittedText ("No other Uhudshaizer instances found (they must run in the same process, not bridged).",
                              r.withTrimmedTop (70).removeFromTop (60), juce::Justification::centredLeft, 3);

        for (size_t i = 0; i < rows.size() && i < entries.size(); ++i)
        {
            paintThumb (g, rows[i].thumb.toFloat(), entries[i]);
            g.setColour (Theme::text);
            g.setFont (Theme::font (13.0f, true));
            const auto nameArea = rows[i].thumb.withX (rows[i].thumb.getRight() + 8).withWidth (180).withHeight (18);
            g.drawText (entries[i].name, nameArea, juce::Justification::centredLeft);
        }
        g.setColour (Theme::purpleHi);
        g.setFont (Theme::font (12.0f));
        g.drawText (status, getLocalBounds().reduced (14, 8).removeFromBottom (16), juce::Justification::centredLeft);
    }

    void InstancePanel::resized()
    {
        layoutClose();
        auto r = content();
        r.removeFromTop (20);
        auto top = r.removeFromTop (26);
        collisionToggle.setBounds (top.removeFromLeft (170));
        search.setBounds (top);
        r.removeFromTop (8);
        for (auto& row : rows)
        {
            auto line = r.removeFromTop (48);
            r.removeFromTop (6);
            row.thumb = line.removeFromLeft (110);
            line.removeFromLeft (8);
            auto buttons = line.removeFromBottom (24);
            const int bw = buttons.getWidth() / 4;
            for (auto* b : { row.show.get(), row.pull.get(), row.push.get(), row.ref.get() })
                b->setBounds (buttons.removeFromLeft (bw).reduced (1, 0));
        }
    }

    // ============================================================================================
    AssistPanel::AssistPanel (UhudshaizerAudioProcessor& p) : FloatingPanel ("ASSIST"), processor (p)
    {
        for (auto* b : { &fixAllButton, &unmaskButton, &profileButton })
        {
            addAndMakeVisible (b);
            b->setColour (juce::TextButton::buttonColourId, Theme::purple.withAlpha (0.25f));
        }
        addAndMakeVisible (instanceBox);
        addAndMakeVisible (profileBox);
        instanceBox.setTextWhenNothingSelected ("Another instance...");
        profileBox.addItemList (Assist::profileNames(), 1);
        profileBox.setSelectedItemIndex (0, juce::dontSendNotification);

        fixAllButton.setTooltip ("Create a narrow dynamic cut for every resonance found");
        fixAllButton.onClick = [this]
        {
            std::vector<BandParams> list;
            for (auto& row : rows) list.push_back (Assist::fixForResonance (row));
            if (list.empty()) return;
            processor.applyBands (list, false);
            status = "Added " + juce::String ((int) list.size()) + " dynamic cuts";
            repaint();
        };

        unmaskButton.setTooltip ("Cut gently where the chosen instance is strongest, so it can be heard");
        unmaskButton.onClick = [this]
        {
            const int idx = instanceBox.getSelectedItemIndex();
            if (! juce::isPositiveAndBelow (idx, (int) instanceIds.size())) { status = "Choose an instance first"; repaint(); return; }
            InstanceRegistry::Entry e;
            if (! processor.registry->getEntry (instanceIds[(size_t) idx], e) || e.spectrum.empty()) return;
            const auto bands = Assist::unmask (currentSpectrumNoTilt (Analyzer::Post), e.spectrum, 3);
            if (bands.empty()) { status = "No strong overlap found"; repaint(); return; }
            processor.applyBands (bands, false);
            status = "Made room for " + e.name + " (" + juce::String ((int) bands.size()) + " cuts)";
            repaint();
        };

        profileButton.setTooltip ("Shape the signal toward a typical tonal balance");
        profileButton.onClick = [this]
        {
            auto& m = processor.eqMatch;
            const int idx = juce::jmax (0, profileBox.getSelectedItemIndex());
            m.setReferenceSpectrum (Assist::profileCurve (idx), Assist::profileNames()[idx]);
            if (! processor.analyzer.isAveraging() || processor.analyzer.getAverageFrames (Analyzer::Pre) == 0)
                m.setCurrentSpectrum (currentSpectrumNoTilt (Analyzer::Pre));
            else
                m.setCurrentSpectrum (processor.analyzer.getAverage (Analyzer::Pre));
            const auto bands = m.computeBands();
            if (bands.empty()) { status = "Play some audio first"; repaint(); return; }
            processor.applyBands (bands, true);
            status = "Matched to \"" + Assist::profileNames()[idx] + "\"";
            repaint();
        };
        status = "Play audio: resonances appear here and as red rings";
    }

    AssistPanel::~AssistPanel() = default;

    std::vector<float> AssistPanel::currentSpectrumNoTilt (Analyzer::Source src) const
    {
        auto spec = processor.analyzer.getSpectrum (src);
        for (int i = 0; i < Analyzer::kDisplayPoints; ++i)
            spec[(size_t) i] -= processor.analyzer.settings.tiltDbPerOct * std::log2 (Analyzer::pointToFrequency (i) / 1000.0f);
        return spec;
    }

    void AssistPanel::visibilityChanged()
    {
        if (isVisible())
        {
            instanceBox.clear (juce::dontSendNotification);
            instanceIds.clear();
            int i = 1;
            for (auto& e : processor.registry->getOthers (processor.getInstanceId()))
            {
                instanceBox.addItem (e.name, i++);
                instanceIds.push_back (e.id);
            }
            timerCallback();
            startTimerHz (3);
        }
        else
        {
            stopTimer();
            if (onResonancesChanged) onResonancesChanged ({});
        }
    }

    void AssistPanel::timerCallback()
    {
        if (isMouseOverOrDragging (true) && ! rows.empty()) return;   // don't move buttons under the mouse

        const auto found = Assist::findResonances (currentSpectrumNoTilt (Analyzer::Post), 5);
        rows.clear();
        fixButtons.clear();
        std::vector<Analyzer::Peak> marks;
        const float tilt = processor.analyzer.settings.tiltDbPerOct;
        for (auto& r : found)
        {
            rows.push_back (r);
            const juce::String f = r.freq >= 1000.0f ? juce::String (r.freq / 1000.0f, 2) + " kHz" : juce::String (r.freq, 0) + " Hz";
            auto* b = fixButtons.add (new juce::TextButton (f + "   +" + juce::String (r.excessDb, 1) + " dB   Fix"));
            b->onClick = [this, r]
            {
                processor.applyBands ({ Assist::fixForResonance (r) }, false);
                status = "Dynamic cut added at " + juce::String (r.freq, 0) + " Hz";
                repaint();
            };
            addAndMakeVisible (b);
            marks.push_back ({ r.freq, r.levelDb + tilt * std::log2 (r.freq / 1000.0f) });
        }
        fixAllButton.setEnabled (! rows.empty());
        if (onResonancesChanged) onResonancesChanged (marks);
        resized();
        repaint();
    }

    void AssistPanel::paint (juce::Graphics& g)
    {
        FloatingPanel::paint (g);
        g.setFont (Theme::font (11.0f, true));
        g.setColour (Theme::textDim);
        g.drawText ("RESONANCES", resArea.withHeight (14), juce::Justification::centredLeft);
        g.drawText ("UNMASK", unmaskArea.withHeight (14), juce::Justification::centredLeft);
        g.drawText ("TARGET PROFILE", profileArea.withHeight (14), juce::Justification::centredLeft);
        if (rows.empty())
        {
            g.setFont (Theme::font (12.0f));
            g.drawText ("No resonances found", resArea.withTrimmedTop (18).withHeight (20), juce::Justification::centredLeft);
        }
        g.setColour (Theme::purpleHi);
        g.setFont (Theme::font (12.0f));
        g.drawFittedText (status, getLocalBounds().reduced (14, 8).removeFromBottom (30), juce::Justification::centredLeft, 2);
    }

    void AssistPanel::resized()
    {
        layoutClose();
        auto r = content();
        resArea = r.removeFromTop (16 + 5 * 26 + 30);
        auto ra = resArea.withTrimmedTop (18);
        for (auto* b : fixButtons)
        {
            b->setBounds (ra.removeFromTop (24));
            ra.removeFromTop (2);
        }
        fixAllButton.setBounds (resArea.removeFromBottom (26).removeFromRight (90));

        r.removeFromTop (8);
        unmaskArea = r.removeFromTop (16 + 28);
        auto ua = unmaskArea.withTrimmedTop (18);
        unmaskButton.setBounds (ua.removeFromRight (96));
        ua.removeFromRight (6);
        instanceBox.setBounds (ua);

        r.removeFromTop (8);
        profileArea = r.removeFromTop (16 + 28);
        auto pa = profileArea.withTrimmedTop (18);
        profileButton.setBounds (pa.removeFromRight (120));
        pa.removeFromRight (6);
        profileBox.setBounds (pa);
    }

    // ============================================================================================
    namespace
    {
        const juce::Colour boostColour { 0xff4fd8ff };

        juce::String hzText (float f)
        {
            return f >= 1000.0f ? juce::String (f / 1000.0f, f >= 10000.0f ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz";
        }

        juce::String gainText (const Detect::Suggestion& s)
        {
            if (s.kind == Detect::Kind::Rumble) return "Low Cut";
            const bool dyn = s.kind == Detect::Kind::Resonance || s.kind == Detect::Kind::Dynamic;
            const float g = dyn ? s.band.dynRange : s.band.gain;
            if (s.kind == Detect::Kind::Dynamic) return juce::String (g, 1) + " dB dyn";
            return (g > 0.0f ? "+" : "") + juce::String (g, 1) + " dB";
        }
    }

    DetectPanel::DetectPanel (UhudshaizerAudioProcessor& p) : FloatingPanel ("DETECT"), processor (p)
    {
        addAndMakeVisible (sourceBox);
        sourceBox.addItemList (Detect::sourceNames(), 1);
        sourceBox.setSelectedItemIndex ((int) processor.uiSettings.getProperty ("detectSource", 0), juce::dontSendNotification);
        sourceBox.setTooltip (UTF8 ("\xd0\xa7\xd1\x82\xd0\xbe \xd0\xb7\xd0\xb0 \xd0\xb7\xd0\xb2\xd1\x83\xd0\xba: \xd0\xbe\xd1\x82 \xd1\x8d\xd1\x82\xd0\xbe\xd0\xb3\xd0\xbe \xd0\xb7\xd0\xb0\xd0\xb2\xd0\xb8\xd1\x81\xd0\xb8\xd1\x82, \xd0\xba\xd0\xb0\xd0\xba\xd0\xbe\xd0\xb9 \xd0\xb1\xd0\xb0\xd0\xbb\xd0\xb0\xd0\xbd\xd1\x81 \xd1\x81\xd1\x87\xd0\xb8\xd1\x82\xd0\xb0\xd0\xb5\xd1\x82\xd1\x81\xd1\x8f \xd0\xbf\xd1\x80\xd0\xb0\xd0\xb2\xd0\xb8\xd0\xbb\xd1\x8c\xd0\xbd\xd1\x8b\xd0\xbc"));
        sourceBox.onChange = [this]
        {
            processor.uiSettings.setProperty ("detectSource", sourceBox.getSelectedItemIndex(), nullptr);
            reanalyse (true);
        };

        addAndMakeVisible (amount);
        amount.setSliderStyle (juce::Slider::LinearBar);
        amount.setRange (0.0, 100.0, 1.0);
        amount.setTextValueSuffix (" %");
        amount.setValue ((double) processor.uiSettings.getProperty ("detectAmount", 70.0), juce::dontSendNotification);
        amount.setDoubleClickReturnValue (true, 70.0);
        amount.setTooltip (UTF8 ("\xd0\xa1\xd0\xb8\xd0\xbb\xd0\xb0 \xd0\xbf\xd1\x80\xd0\xb5\xd0\xb4\xd0\xbb\xd0\xbe\xd0\xb6\xd0\xb5\xd0\xbd\xd0\xbd\xd1\x8b\xd1\x85 \xd0\xbf\xd1\x80\xd0\xb0\xd0\xb2\xd0\xbe\xd0\xba: 100 % \xd0\xb8\xd1\x81\xd0\xbf\xd1\x80\xd0\xb0\xd0\xb2\xd0\xbb\xd1\x8f\xd0\xb5\xd1\x82 \xd0\xbe\xd1\x82\xd0\xba\xd0\xbb\xd0\xbe\xd0\xbd\xd0\xb5\xd0\xbd\xd0\xb8\xd0\xb5 \xd1\x86\xd0\xb5\xd0\xbb\xd0\xb8\xd0\xba\xd0\xbe\xd0\xbc"));
        amount.onValueChange = [this]
        {
            processor.uiSettings.setProperty ("detectAmount", amount.getValue(), nullptr);
            reanalyse (true);
        };

        for (auto* b : { &listenButton, &applyAllButton })
        {
            addAndMakeVisible (b);
            b->setColour (juce::TextButton::buttonColourId, Theme::purple.withAlpha (0.25f));
        }
        listenButton.setButtonText (UTF8 ("\xd0\xa1\xd0\xbb\xd1\x83\xd1\x88\xd0\xb0\xd1\x82\xd1\x8c \xd0\xb7\xd0\xb0\xd0\xbd\xd0\xbe\xd0\xb2\xd0\xbe"));
        applyAllButton.setButtonText (UTF8 ("\xd0\x9f\xd1\x80\xd0\xb8\xd0\xbc\xd0\xb5\xd0\xbd\xd0\xb8\xd1\x82\xd1\x8c \xd0\xb2\xd1\x81\xd1\x91"));
        listenButton.onClick = [this] { startListening(); };
        applyAllButton.onClick = [this] { applyAll(); };
    }

    DetectPanel::~DetectPanel() = default;

    Detect::Options DetectPanel::options() const
    {
        Detect::Options o;
        o.source = juce::jmax (0, sourceBox.getSelectedItemIndex());
        o.amount = (float) amount.getValue() / 100.0f;
        o.sampleRate = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 44100.0;
        o.temporal = temporal.valid() ? &temporal : nullptr;
        return o;
    }

    void DetectPanel::startListening()
    {
        temporal = {};
        processor.analyzer.startDetect();
        listening = true;
        progress = 0.0;
        suggestions.clear();
        signature.clear();
        highlight = -1;
        rebuildRows();
        status = UTF8 ("\xd0\x92\xd0\xba\xd0\xbb\xd1\x8e\xd1\x87\xd0\xb8 \xd0\xb2\xd0\xbe\xd1\x81\xd0\xbf\xd1\x80\xd0\xbe\xd0\xb8\xd0\xb7\xd0\xb2\xd0\xb5\xd0\xb4\xd0\xb5\xd0\xbd\xd0\xb8\xd0\xb5: DETECT \xd1\x81\xd0\xbb\xd1\x83\xd1\x88\xd0\xb0\xd0\xb5\xd1\x82 5 \xd1\x81\xd0\xb5\xd0\xba\xd1\x83\xd0\xbd\xd0\xb4 \xd0\xb7\xd0\xb2\xd1\x83\xd0\xba\xd0\xb0");
        notify();
        resized();
        repaint();
    }

    void DetectPanel::setInputSpectrum (std::vector<float> spectrumDb)
    {
        input = std::move (spectrumDb);
        listening = false;
        processor.analyzer.stopDetect();
        reanalyse (true);
    }

    void DetectPanel::visibilityChanged()
    {
        if (isVisible())
        {
            if (input.empty() && ! listening) startListening();
            else notify();
            startTimerHz (10);
        }
        else
        {
            stopTimer();
            if (listening) { processor.analyzer.stopDetect(); listening = false; }
            highlight = -1;
            if (onSuggestionsChanged) onSuggestionsChanged ({}, -1);
        }
    }

    void DetectPanel::timerCallback()
    {
        if (listening)
        {
            const double secs = processor.analyzer.getDetectSeconds (Analyzer::Pre);
            progress = juce::jlimit (0.0, 1.0, secs / kListenSeconds);
            if (secs >= kListenSeconds)
            {
                temporal = processor.analyzer.getDetectTemporal (Analyzer::Pre);
                setInputSpectrum (processor.analyzer.getDetectAverage (Analyzer::Pre));
            }
            else
            {
                status = secs > 0.05 ? UTF8 ("\xd0\xa1\xd0\xbb\xd1\x83\xd1\x88\xd0\xb0\xd1\x8e... ") + juce::String (secs, 1) + " / " + juce::String (kListenSeconds, 0) + UTF8 (" \xd1\x81")
                                     : UTF8 ("\xd0\x92\xd0\xba\xd0\xbb\xd1\x8e\xd1\x87\xd0\xb8 \xd0\xb2\xd0\xbe\xd1\x81\xd0\xbf\xd1\x80\xd0\xbe\xd0\xb8\xd0\xb7\xd0\xb2\xd0\xb5\xd0\xb4\xd0\xb5\xd0\xbd\xd0\xb8\xd0\xb5: DETECT \xd1\x81\xd0\xbb\xd1\x83\xd1\x88\xd0\xb0\xd0\xb5\xd1\x82 5 \xd1\x81\xd0\xb5\xd0\xba\xd1\x83\xd0\xbd\xd0\xb4 \xd0\xb7\xd0\xb2\xd1\x83\xd0\xba\xd0\xb0");
                repaint();
            }
            return;
        }
        if (! input.empty()) reanalyse (false);    // follows manual EQ edits live
    }

    void DetectPanel::reanalyse (bool force)
    {
        if (input.empty() || listening) return;
        auto found = Detect::analyse (input, processor.readBandParams(), options());

        juce::String sig;
        for (auto& s : found)
            sig << s.name << juce::roundToInt (s.freq) << ":" << juce::roundToInt (2.0f * (s.band.gain + s.band.dynRange)) << ";";
        if (! force && (sig == signature || isMouseOverOrDragging (true))) return;

        signature = sig;
        suggestions = std::move (found);
        highlight = -1;
        if (suggestions.empty())
            status = UTF8 ("\xd0\x91\xd0\xb0\xd0\xbb\xd0\xb0\xd0\xbd\xd1\x81 \xd0\xb2 \xd0\xbf\xd0\xbe\xd1\x80\xd1\x8f\xd0\xb4\xd0\xba\xd0\xb5: \xd1\x8f\xd0\xb2\xd0\xbd\xd1\x8b\xd1\x85 \xd0\xbf\xd1\x80\xd0\xbe\xd0\xb1\xd0\xbb\xd0\xb5\xd0\xbc \xd0\xbd\xd0\xb5 \xd0\xbd\xd0\xb0\xd0\xb9\xd0\xb4\xd0\xb5\xd0\xbd\xd0\xbe");
        else
            status = UTF8 ("\xd0\x9d\xd0\xb0\xd0\xb2\xd0\xb5\xd0\xb4\xd0\xb8 \xd0\xbd\xd0\xb0 \xd1\x81\xd1\x82\xd1\x80\xd0\xbe\xd0\xba\xd1\x83, \xd1\x87\xd1\x82\xd0\xbe\xd0\xb1\xd1\x8b \xd1\x83\xd0\xb2\xd0\xb8\xd0\xb4\xd0\xb5\xd1\x82\xd1\x8c \xd0\xb5\xd1\x91 \xd0\xbd\xd0\xb0 \xd0\xb3\xd1\x80\xd0\xb0\xd1\x84\xd0\xb8\xd0\xba\xd0\xb5");
        rebuildRows();
        notify();
        resized();
        repaint();
    }

    void DetectPanel::rebuildRows()
    {
        applyButtons.clear();
        for (int i = 0; i < (int) suggestions.size(); ++i)
        {
            auto* b = applyButtons.add (new juce::TextButton (UTF8 ("\xd0\x9f\xd1\x80\xd0\xb8\xd0\xbc\xd0\xb5\xd0\xbd\xd0\xb8\xd1\x82\xd1\x8c")));
            b->setColour (juce::TextButton::buttonColourId, Theme::purple.withAlpha (0.3f));
            b->setTooltip (suggestions[(size_t) i].hint);
            b->onClick = [this, i] { applySuggestion (i); };
            addAndMakeVisible (b);
        }
        applyAllButton.setEnabled (! suggestions.empty() && ! listening);
    }

    void DetectPanel::notify()
    {
        if (onSuggestionsChanged) onSuggestionsChanged (suggestions, highlight);
    }

    void DetectPanel::applySuggestion (int index)
    {
        if (! juce::isPositiveAndBelow (index, (int) suggestions.size())) return;
        const auto s = suggestions[(size_t) index];
        processor.applyBands ({ s.band }, false);
        reanalyse (true);
        status = UTF8 ("\xd0\x94\xd0\xbe\xd0\xb1\xd0\xb0\xd0\xb2\xd0\xbb\xd0\xb5\xd0\xbd\xd0\xbe: ") + s.name + " (" + hzText (s.band.freq) + ")";
        repaint();
    }

    void DetectPanel::applyAll()
    {
        if (suggestions.empty()) return;
        std::vector<BandParams> list;
        for (auto& s : suggestions) list.push_back (s.band);
        const int n = (int) list.size();
        processor.applyBands (list, false);
        reanalyse (true);
        status = UTF8 ("\xd0\x94\xd0\xbe\xd0\xb1\xd0\xb0\xd0\xb2\xd0\xbb\xd0\xb5\xd0\xbd\xd0\xbe \xd0\xbf\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81: ") + juce::String (n);
        repaint();
    }

    void DetectPanel::setHighlight (int index)
    {
        if (index == highlight) return;
        highlight = index;
        notify();
        repaint();
    }

    juce::Rectangle<int> DetectPanel::rowBounds (int index) const
    {
        return listArea.withHeight (30).translated (0, index * 32);
    }

    void DetectPanel::mouseMove (const juce::MouseEvent& e)
    {
        int h = -1;
        for (int i = 0; i < (int) suggestions.size(); ++i)
            if (rowBounds (i).contains (e.getPosition())) h = i;
        setHighlight (h);
    }

    void DetectPanel::mouseExit (const juce::MouseEvent&) { setHighlight (-1); }

    void DetectPanel::paint (juce::Graphics& g)
    {
        FloatingPanel::paint (g);
        auto c = content();
        g.setFont (Theme::font (12.0f));
        g.setColour (Theme::textDim);
        g.drawText (UTF8 ("\xd0\x97\xd0\xb2\xd1\x83\xd0\xba"), c.getX(), c.getY(), 40, 26, juce::Justification::centredLeft);
        g.drawText (UTF8 ("\xd0\xa1\xd0\xb8\xd0\xbb\xd0\xb0"), c.getX() + 206, c.getY(), 40, 26, juce::Justification::centredLeft);

        if (listening)
        {
            auto bar = listArea.withSizeKeepingCentre (listArea.getWidth() - 20, 10).translated (0, -10).toFloat();
            g.setColour (Theme::panelHi);
            g.fillRoundedRectangle (bar, 5.0f);
            g.setGradientFill (juce::ColourGradient (Theme::purple, bar.getX(), 0, Theme::purpleHi, bar.getRight(), 0, false));
            g.fillRoundedRectangle (bar.withWidth (juce::jmax (10.0f, bar.getWidth() * (float) progress)), 5.0f);
            g.setColour (Theme::text);
            g.setFont (Theme::font (13.0f));
            g.drawFittedText (status, listArea.withTrimmedTop (listArea.getHeight() / 2 + 6).withHeight (40), juce::Justification::centredTop, 2);
            return;
        }

        if (input.empty()) return;
        if (suggestions.empty())
        {
            g.setColour (Theme::green);
            g.setFont (Theme::font (14.0f, true));
            g.drawFittedText (status, listArea, juce::Justification::centred, 2);
            return;
        }

        for (int i = 0; i < (int) suggestions.size(); ++i)
        {
            const auto& s = suggestions[(size_t) i];
            auto r = rowBounds (i);
            const auto col = s.isCut() ? Theme::redHi : boostColour;
            g.setColour (i == highlight ? Theme::panelHi.brighter (0.15f) : Theme::panelHi.withAlpha (0.6f));
            g.fillRoundedRectangle (r.toFloat(), 6.0f);
            if (i == highlight)
            {
                g.setColour (col.withAlpha (0.7f));
                g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.0f, 1.0f);
            }

            // arrow: down = remove, up = add
            const float cx = (float) r.getX() + 13.0f, cy = (float) r.getCentreY();
            juce::Path tri;
            if (s.isCut()) tri.addTriangle (cx - 5.0f, cy - 4.0f, cx + 5.0f, cy - 4.0f, cx, cy + 5.0f);
            else           tri.addTriangle (cx - 5.0f, cy + 4.0f, cx + 5.0f, cy + 4.0f, cx, cy - 5.0f);
            g.setColour (col);
            g.fillPath (tri);

            auto t = r.withTrimmedLeft (26).withTrimmedRight (84);
            g.setColour (Theme::text);
            g.setFont (Theme::font (13.0f, true));
            g.drawFittedText (s.name, t.removeFromLeft (148), juce::Justification::centredLeft, 1, 0.8f);
            g.setColour (Theme::textDim);
            g.setFont (Theme::font (12.0f));
            g.drawText (hzText (s.freq), t.removeFromLeft (64), juce::Justification::centredLeft);
            g.setColour (col);
            g.drawText (gainText (s), t, juce::Justification::centredLeft);
        }

        g.setColour (Theme::purpleHi);
        g.setFont (Theme::font (12.0f));
        const auto& shown = juce::isPositiveAndBelow (highlight, (int) suggestions.size())
                              ? suggestions[(size_t) highlight].hint : status;
        g.drawFittedText (shown, getLocalBounds().reduced (14, 8).removeFromBottom (22), juce::Justification::centredLeft, 1);
    }

    void DetectPanel::resized()
    {
        layoutClose();
        auto c = content();
        auto top = c.removeFromTop (26);
        top.removeFromLeft (40);
        sourceBox.setBounds (top.removeFromLeft (156));
        top.removeFromLeft (50);
        amount.setBounds (top);

        c.removeFromTop (10);
        auto buttons = c.removeFromBottom (54).removeFromTop (26);
        listenButton.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2 - 3));
        buttons.removeFromLeft (6);
        applyAllButton.setBounds (buttons);
        listArea = c;

        for (int i = 0; i < applyButtons.size(); ++i)
        {
            applyButtons[i]->setBounds (rowBounds (i).removeFromRight (80).reduced (3, 3));
            applyButtons[i]->setVisible (! listening);
        }
        listenButton.setEnabled (! listening);
        applyAllButton.setEnabled (! suggestions.empty() && ! listening);
    }


    // ============================================================================================
    ArtistPanel::ArtistPanel (UhudshaizerAudioProcessor& p) : FloatingPanel ("ARTIST"), processor (p)
    {
        addAndMakeVisible (undoButton);
        undoButton.setButtonText (UTF8 ("\xd0\x9e\xd1\x82\xd0\xbc\xd0\xb5\xd0\xbd\xd0\xb8\xd1\x82\xd1\x8c"));
        undoButton.setColour (juce::TextButton::buttonColourId, Theme::purple.withAlpha (0.25f));
        undoButton.onClick = [this]
        {
            processor.undoManager.undo();
            applied = -1;
            status = UTF8 ("\xd0\x92\xd0\xb5\xd1\x80\xd0\xbd\xd1\x83\xd0\xbb \xd0\xba\xd0\xb0\xd0\xba \xd0\xb1\xd1\x8b\xd0\xbb\xd0\xbe");
            repaint();
        };
        status = UTF8 ("\xd0\x9f\xd1\x80\xd0\xb5\xd1\x81\xd0\xb5\xd1\x82\xd1\x8b \xd0\xb4\xd0\xbb\xd1\x8f \xd0\xb2\xd0\xbe\xd0\xba\xd0\xb0\xd0\xbb\xd0\xb0 \xd0\xb2 \xd1\x81\xd1\x82\xd0\xb8\xd0\xbb\xd0\xb5 \xd0\xb0\xd1\x80\xd1\x82\xd0\xb8\xd1\x81\xd1\x82\xd0\xbe\xd0\xb2. \xd0\xad\xd1\x82\xd0\xbe \xd0\xbe\xd1\x82\xd0\xbf\xd1\x80\xd0\xb0\xd0\xb2\xd0\xbd\xd0\xb0\xd1\x8f \xd1\x82\xd0\xbe\xd1\x87\xd0\xba\xd0\xb0: \xd0\xbf\xd0\xbe\xd0\xb4\xd1\x81\xd1\x82\xd1\x80\xd0\xbe\xd0\xb9 \xd0\xbf\xd0\xbe\xd0\xb4 \xd1\x81\xd0\xb2\xd0\xbe\xd0\xb9 \xd0\xb3\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81");
    }

    juce::Rectangle<int> ArtistPanel::cardBounds (int index) const
    {
        auto c = content().withTrimmedBottom (62);
        const int cols = 2, rows = (int) (Artists::all().size() + 1) / 2;
        const int gap = 8;
        const int w = (c.getWidth() - gap) / cols, h = (c.getHeight() - gap * (rows - 1)) / juce::jmax (1, rows);
        return { c.getX() + (index % cols) * (w + gap), c.getY() + (index / cols) * (h + gap), w, h };
    }

    void ArtistPanel::resized()
    {
        layoutClose();
        auto c = content();
        undoButton.setBounds (c.removeFromBottom (54).removeFromTop (26).removeFromRight (110));
    }

    void ArtistPanel::paint (juce::Graphics& g)
    {
        FloatingPanel::paint (g);
        const auto& presets = Artists::all();
        for (int i = 0; i < (int) presets.size(); ++i)
        {
            const auto& p = presets[(size_t) i];
            const auto r = cardBounds (i).toFloat();
            const bool hi = i == hover, on = i == applied;
            g.setColour (on ? p.colour.withAlpha (0.22f) : Theme::panelHi.withAlpha (hi ? 0.95f : 0.6f));
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (p.colour.withAlpha (on ? 1.0f : hi ? 0.8f : 0.35f));
            g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, on ? 1.6f : 1.0f);
            g.setColour (p.colour);
            g.fillRoundedRectangle (r.withWidth (4.0f).reduced (0.0f, 8.0f).translated (6.0f, 0.0f), 2.0f);

            auto t = r.reduced (18.0f, 7.0f);
            g.setColour (Theme::text);
            g.setFont (Theme::font (15.0f, true));
            g.drawText (p.name, t.removeFromTop (19.0f), juce::Justification::centredLeft);
            g.setColour (p.colour.withAlpha (0.9f));
            g.setFont (Theme::font (11.0f));
            g.drawText (p.tag + (p.rage ? juce::String (" + rage") : juce::String()), t.removeFromTop (15.0f), juce::Justification::centredLeft);
            g.setColour (Theme::textDim);
            g.setFont (Theme::font (11.5f));
            g.drawFittedText (p.description, t.toNearestInt(), juce::Justification::topLeft, 2, 0.9f);
        }

        g.setColour (Theme::purpleHi);
        g.setFont (Theme::font (12.0f));
        auto bottom = content().removeFromBottom (54).removeFromTop (26);
        bottom.removeFromRight (120);
        g.drawFittedText (status, bottom, juce::Justification::centredLeft, 2, 0.85f);
    }

    void ArtistPanel::mouseMove (const juce::MouseEvent& e)
    {
        int h = -1;
        for (int i = 0; i < (int) Artists::all().size(); ++i)
            if (cardBounds (i).contains (e.getPosition())) h = i;
        if (h != hover)
        {
            hover = h;
            setMouseCursor (h >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void ArtistPanel::mouseExit (const juce::MouseEvent&) { hover = -1; repaint(); }

    void ArtistPanel::mouseDown (const juce::MouseEvent& e)
    {
        for (int i = 0; i < (int) Artists::all().size(); ++i)
            if (cardBounds (i).contains (e.getPosition()))
            {
                applyPreset (i);
                return;
            }
        FloatingPanel::mouseDown (e);       // title bar drag
    }

    void ArtistPanel::applyPreset (int index)
    {
        const auto& presets = Artists::all();
        if (! juce::isPositiveAndBelow (index, (int) presets.size())) return;
        Artists::apply (processor, presets[(size_t) index]);
        applied = index;
        status = UTF8 ("\xd0\x9f\xd1\x80\xd0\xb8\xd0\xbc\xd0\xb5\xd0\xbd\xd0\xb5\xd0\xbd\xd0\xbe: ") + presets[(size_t) index].name
                 + (presets[(size_t) index].rage ? UTF8 (" (\xd0\xb2\xd0\xba\xd0\xbb\xd1\x8e\xd1\x87\xd1\x91\xd0\xbd Rage \xd0\xb4\xd0\xbb\xd1\x8f \xd0\xb4\xd1\x80\xd0\xb0\xd0\xb9\xd0\xb2\xd0\xb0)") : juce::String());
        repaint();
    }

    // ============================================================================================
    HelpOverlay::HelpOverlay() { setAlwaysOnTop (true); }

    void HelpOverlay::paint (juce::Graphics& g)
    {
        g.fillAll (Theme::bg0.withAlpha (0.94f));
        auto r = getLocalBounds().reduced (40, 28);
        g.setColour (Theme::purpleHi);
        g.setFont (Theme::font (22.0f, true));
        g.drawText (UTF8 ("UHUDSHAIZER PRO \xe2\x80\x94 \xd1\x83\xd0\xbf\xd1\x80\xd0\xb0\xd0\xb2\xd0\xbb\xd0\xb5\xd0\xbd\xd0\xb8\xd0\xb5"), r.removeFromTop (34), juce::Justification::centredLeft);
        r.removeFromTop (10);

        const juce::String left = UTF8 (
            "\xd0\x93\xd0\xa0\xd0\x90\xd0\xa4\xd0\x98\xd0\x9a\n"
            "\xe2\x80\xa2 \xd0\x94\xd0\xb2\xd0\xbe\xd0\xb9\xd0\xbd\xd0\xbe\xd0\xb9 \xd0\xba\xd0\xbb\xd0\xb8\xd0\xba \xd0\xbf\xd0\xbe \xd0\xbf\xd1\x83\xd1\x81\xd1\x82\xd0\xbe\xd0\xbc\xd1\x83 \xd0\xbc\xd0\xb5\xd1\x81\xd1\x82\xd1\x83 \xe2\x80\x94 \xd1\x81\xd0\xbe\xd0\xb7\xd0\xb4\xd0\xb0\xd1\x82\xd1\x8c \xd0\xbf\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81\xd1\x83 (\xd1\x83 \xd0\xba\xd1\x80\xd0\xb0\xd1\x91\xd0\xb2 \xe2\x80\x94 HP/LP)\n"
            "\xe2\x80\xa2 \xd0\x9f\xd0\xb5\xd1\x80\xd0\xb5\xd1\x82\xd0\xb0\xd1\x81\xd0\xba\xd0\xb8\xd0\xb2\xd0\xb0\xd0\xbd\xd0\xb8\xd0\xb5 \xd1\x82\xd0\xbe\xd1\x87\xd0\xba\xd0\xb8 \xe2\x80\x94 \xd1\x87\xd0\xb0\xd1\x81\xd1\x82\xd0\xbe\xd1\x82\xd0\xb0 \xd0\xb8 \xd1\x83\xd1\x81\xd0\xb8\xd0\xbb\xd0\xb5\xd0\xbd\xd0\xb8\xd0\xb5; Shift \xe2\x80\x94 \xd1\x82\xd0\xbe\xd1\x87\xd0\xbd\xd0\xbe\n"
            "\xe2\x80\xa2 \xd0\x9a\xd0\xbe\xd0\xbb\xd0\xb5\xd1\x81\xd0\xbe \xd0\xbc\xd1\x8b\xd1\x88\xd0\xb8 \xd0\xbd\xd0\xb0\xd0\xb4 \xd1\x82\xd0\xbe\xd1\x87\xd0\xba\xd0\xbe\xd0\xb9 \xe2\x80\x94 Q; Ctrl+\xd0\xbf\xd0\xb5\xd1\x80\xd0\xb5\xd1\x82\xd0\xb0\xd1\x81\xd0\xba\xd0\xb8\xd0\xb2\xd0\xb0\xd0\xbd\xd0\xb8\xd0\xb5 \xe2\x80\x94 Q\n"
            "\xe2\x80\xa2 \xd0\x94\xd0\xb2\xd0\xbe\xd0\xb9\xd0\xbd\xd0\xbe\xd0\xb9 \xd0\xba\xd0\xbb\xd0\xb8\xd0\xba \xd0\xbf\xd0\xbe \xd1\x82\xd0\xbe\xd1\x87\xd0\xba\xd0\xb5 \xe2\x80\x94 bypass \xd0\xbf\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81\xd1\x8b\n"
            "\xe2\x80\xa2 Alt+\xd0\xba\xd0\xbb\xd0\xb8\xd0\xba \xd0\xb8\xd0\xbb\xd0\xb8 Delete \xe2\x80\x94 \xd1\x83\xd0\xb4\xd0\xb0\xd0\xbb\xd0\xb8\xd1\x82\xd1\x8c \xd0\xbf\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81\xd1\x83\n"
            "\xe2\x80\xa2 \xd0\x9f\xd1\x80\xd0\xb0\xd0\xb2\xd1\x8b\xd0\xb9 \xd0\xba\xd0\xbb\xd0\xb8\xd0\xba \xd0\xbf\xd0\xbe \xd1\x82\xd0\xbe\xd1\x87\xd0\xba\xd0\xb5 \xe2\x80\x94 \xd0\xbc\xd0\xb5\xd0\xbd\xd1\x8e: \xd1\x82\xd0\xb8\xd0\xbf, \xd1\x81\xd1\x82\xd0\xb5\xd1\x80\xd0\xb5\xd0\xbe, dynamic, copy/paste, MIDI learn\n"
            "\xe2\x80\xa2 Ctrl+\xd0\xba\xd0\xbe\xd0\xbb\xd0\xb5\xd1\x81\xd0\xbe \xe2\x80\x94 \xd0\xbc\xd0\xb0\xd1\x81\xd1\x88\xd1\x82\xd0\xb0\xd0\xb1 \xd1\x87\xd0\xb0\xd1\x81\xd1\x82\xd0\xbe\xd1\x82, Shift+\xd0\xba\xd0\xbe\xd0\xbb\xd0\xb5\xd1\x81\xd0\xbe \xe2\x80\x94 \xd1\x81\xd0\xb4\xd0\xb2\xd0\xb8\xd0\xb3\n\n"
            "\xd0\x98\xd0\x9d\xd0\xa1\xd0\xa2\xd0\xa0\xd0\xa3\xd0\x9c\xd0\x95\xd0\x9d\xd0\xa2\xd0\xab\n"
            "\xe2\x80\xa2 Sketch \xe2\x80\x94 \xd0\xbd\xd0\xb0\xd1\x80\xd0\xb8\xd1\x81\xd1\x83\xd0\xb9 \xd0\xba\xd1\x80\xd0\xb8\xd0\xb2\xd1\x83\xd1\x8e, \xd0\xbf\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81\xd1\x8b \xd1\x81\xd0\xbe\xd0\xb7\xd0\xb4\xd0\xb0\xd0\xb4\xd1\x83\xd1\x82\xd1\x81\xd1\x8f \xd1\x81\xd0\xb0\xd0\xbc\xd0\xb8\n"
            "\xe2\x80\xa2 Grab \xe2\x80\x94 \xd1\x85\xd0\xb2\xd0\xb0\xd1\x82\xd0\xb0\xd0\xb9 \xd0\xbf\xd0\xb8\xd0\xba \xd1\x81\xd0\xbf\xd0\xb5\xd0\xba\xd1\x82\xd1\x80\xd0\xb0 \xd0\xb8 \xd1\x82\xd1\x8f\xd0\xbd\xd0\xb8\n"
            "\xe2\x80\xa2 Match \xe2\x80\x94 EQ Match \xd0\xbf\xd0\xbe \xd1\x84\xd0\xb0\xd0\xb9\xd0\xbb\xd1\x83 \xd0\xb8\xd0\xbb\xd0\xb8 \xd0\xb4\xd1\x80\xd1\x83\xd0\xb3\xd0\xbe\xd0\xbc\xd1\x83 \xd1\x8d\xd0\xba\xd0\xb7\xd0\xb5\xd0\xbc\xd0\xbf\xd0\xbb\xd1\x8f\xd1\x80\xd1\x83\n"
            "\xe2\x80\xa2 Instances \xe2\x80\x94 \xd1\x81\xd0\xbf\xd0\xb5\xd0\xba\xd1\x82\xd1\x80\xd1\x8b \xd0\xb4\xd1\x80\xd1\x83\xd0\xb3\xd0\xb8\xd1\x85 \xd1\x8d\xd0\xba\xd0\xb7\xd0\xb5\xd0\xbc\xd0\xbf\xd0\xbb\xd1\x8f\xd1\x80\xd0\xbe\xd0\xb2, Collision detection\n"
            "\xe2\x80\xa2 Detect \xe2\x80\x94 \xd1\x81\xd0\xbb\xd1\x83\xd1\x88\xd0\xb0\xd0\xb5\xd1\x82\x20\x35\x20\xd1\x81\x20\xd0\xb7\xd0\xb2\xd1\x83\xd0\xba\xd0\xb0\x2c\x20\xd0\xbd\xd0\xb0\xd1\x85\xd0\xbe\xd0\xb4\xd0\xb8\xd1\x82\x20\xd0\xbc\xd1\x83\xd1\x82\xd1\x8c\x2c\x20\xd1\x80\xd0\xb5\xd0\xb7\xd0\xba\xd0\xbe\xd1\x81\xd1\x82\xd1\x8c\x2c\x20\xd0\xbd\xd0\xb5\xd1\x85\xd0\xb2\xd0\xb0\xd1\x82\xd0\xba\xd1\x83\x20\xd0\xb1\xd0\xb0\xd1\x81\xd0\xb0\x20\xd0\xb8\xd0\xbb\xd0\xb8\x20\xd0\xb2\xd0\xbe\xd0\xb7\xd0\xb4\xd1\x83\xd1\x85\xd0\xb0\x20\xd0\xb8\x20\xd0\xbf\xd1\x80\xd0\xb5\xd0\xb4\xd0\xbb\xd0\xb0\xd0\xb3\xd0\xb0\xd0\xb5\xd1\x82\x20\xd0\xbf\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81\xd1\x8b\x20\x28\xd0\xba\xd0\xbb\xd0\xb8\xd0\xba\x20\xd0\xbf\xd0\xbe\x20\xd0\xbc\xd0\xb5\xd1\x82\xd0\xba\xd0\xb5\x20\xd0\xbd\xd0\xb0\x20\xd0\xb3\xd1\x80\xd0\xb0\xd1\x84\xd0\xb8\xd0\xba\xd0\xb5\x20\xe2\x80\x94\x20\xd0\xbf\xd1\x80\xd0\xb8\xd0\xbc\xd0\xb5\xd0\xbd\xd0\xb8\xd1\x82\xd1\x8c\x29\n\xe2\x80\xa2 ARTIST \xe2\x80\x94 \xd0\xbf\xd1\x80\xd0\xb5\xd1\x81\xd0\xb5\xd1\x82\xd1\x8b \xd0\xb2\xd0\xbe\xd0\xba\xd0\xb0\xd0\xbb\xd0\xb0 \xd0\xb2 \xd1\x81\xd1\x82\xd0\xb8\xd0\xbb\xd0\xb5 Nettspend, Lildrughill, Fendiglock, Protect, Pradabagshawty \xd0\xb8 \xd0\xb4\xd1\x80.\n\xe2\x80\xa2 \xd0\x9f\xd0\xb0\xd0\xbd\xd0\xb5\xd0\xbb\xd1\x8c \xd1\x83 \xd1\x82\xd0\xbe\xd1\x87\xd0\xba\xd0\xb8: \xd1\x82\xd1\x8f\xd0\xbd\xd0\xb8 \xd0\xb7\xd0\xbd\xd0\xb0\xd1\x87\xd0\xb5\xd0\xbd\xd0\xb8\xd1\x8f Hz / dB / Q \xd0\xbc\xd1\x8b\xd1\x88\xd1\x8c\xd1\x8e, \xd0\xba\xd0\xbe\xd0\xbb\xd0\xb5\xd1\x81\xd0\xbe, \xd0\xb4\xd0\xb2\xd0\xbe\xd0\xb9\xd0\xbd\xd0\xbe\xd0\xb9 \xd0\xba\xd0\xbb\xd0\xb8\xd0\xba \xe2\x80\x94 \xd0\xb2\xd0\xb2\xd0\xbe\xd0\xb4; \xd0\xba\xd0\xbd\xd0\xbe\xd0\xbf\xd0\xba\xd0\xb0 \xd1\x84\xd0\xbe\xd1\x80\xd0\xbc\xd1\x8b \xd0\xbe\xd1\x82\xd0\xba\xd1\x80\xd1\x8b\xd0\xb2\xd0\xb0\xd0\xb5\xd1\x82 \xd0\xb2\xd1\x81\xd0\xb5 \xd1\x84\xd0\xbe\xd1\x80\xd0\xbc\xd1\x8b \xd1\x84\xd0\xb8\xd0\xbb\xd1\x8c\xd1\x82\xd1\x80\xd0\xbe\xd0\xb2");

        const juce::String right = UTF8 (
            "\xd0\x9e\xd0\x91\xd0\xa0\xd0\x90\xd0\x91\xd0\x9e\xd0\xa2\xd0\x9a\xd0\x90\n"
            "\xe2\x80\xa2 Zero Latency \xe2\x80\x94 \xd0\xbc\xd0\xb8\xd0\xbd\xd0\xb8\xd0\xbc\xd0\xb0\xd0\xbb\xd1\x8c\xd0\xbd\xd0\xbe-\xd1\x84\xd0\xb0\xd0\xb7\xd0\xbe\xd0\xb2\xd1\x8b\xd0\xb9 IIR, 0 \xd0\xb7\xd0\xb0\xd0\xb4\xd0\xb5\xd1\x80\xd0\xb6\xd0\xba\xd0\xb8\n"
            "\xe2\x80\xa2 Natural Phase \xe2\x80\x94 IIR \xd0\xbd\xd0\xb0 2x, \xd0\xb0\xd0\xbd\xd0\xb0\xd0\xbb\xd0\xbe\xd0\xb3\xd0\xbe\xd0\xb2\xd0\xb0\xd1\x8f \xd0\xa7\xd0\xa5 \xd1\x83 \xd0\x9d\xd0\xb0\xd0\xb9\xd0\xba\xd0\xb2\xd0\xb8\xd1\x81\xd1\x82\xd0\xb0\n"
            "\xe2\x80\xa2 Linear Phase \xe2\x80\x94 FIR, \xd0\xb7\xd0\xb0\xd0\xb4\xd0\xb5\xd1\x80\xd0\xb6\xd0\xba\xd0\xb0 \xd0\xba\xd0\xbe\xd0\xbc\xd0\xbf\xd0\xb5\xd0\xbd\xd1\x81\xd0\xb8\xd1\x80\xd1\x83\xd0\xb5\xd1\x82\xd1\x81\xd1\x8f \xd1\x85\xd0\xbe\xd1\x81\xd1\x82\xd0\xbe\xd0\xbc\n"
            "\xe2\x80\xa2 Dynamic: Range / Threshold / Attack / Release\n"
            "\xe2\x80\xa2 Spectral \xe2\x80\x94 \xd0\xb4\xd0\xb8\xd0\xbd\xd0\xb0\xd0\xbc\xd0\xb8\xd0\xba\xd0\xb0 \xd0\xbf\xd0\xbe \xd0\xbe\xd1\x82\xd0\xb4\xd0\xb5\xd0\xbb\xd1\x8c\xd0\xbd\xd1\x8b\xd0\xbc \xd1\x87\xd0\xb0\xd1\x81\xd1\x82\xd0\xbe\xd1\x82\xd0\xb0\xd0\xbc \xd0\xb2\xd0\xbd\xd1\x83\xd1\x82\xd1\x80\xd0\xb8 \xd0\xbf\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81\xd1\x8b\n\n"
            "RAGE MODE\n"
            "\xe2\x80\xa2 \xd0\x9a\xd0\xbd\xd0\xbe\xd0\xbf\xd0\xba\xd0\xb0 \xc2\xab\xd0\x9c\xd0\x9e\xd0\xa0\xd0\x93\xd0\x9d\xd0\xa3\xd0\xa2\xd0\xac \xd0\xa1\xd0\x9e \xd0\x92\xd0\xa1\xd0\x95\xd0\x99 \xd0\xa1\xd0\x98\xd0\x9b\xd0\xab\xc2\xbb \xd0\xb2\xd0\xba\xd0\xbb\xd1\x8e\xd1\x87\xd0\xb0\xd0\xb5\xd1\x82 \xd0\xb4\xd0\xb8\xd1\x81\xd1\x82\xd0\xbe\xd1\x80\xd1\x88\xd0\xbd \xd0\x9f\xd0\x9e\xd0\xa1\xd0\x9b\xd0\x95 EQ\n"
            "\xe2\x80\xa2 \xd0\xa1\xd0\x9b\xd0\x90\xd0\x91\xd0\x9e / \xd0\xa1\xd0\xa0\xd0\x95\xd0\x94\xd0\x9d\xd0\x95 / \xd0\xa1\xd0\x9e \xd0\x92\xd0\xa1\xd0\x95\xd0\x99 \xd0\xa1\xd0\x98\xd0\x9b\xd0\xab \xe2\x80\x94 \xd1\x83\xd1\x80\xd0\xbe\xd0\xb2\xd0\xbd\xd0\xb8 \xd0\xb4\xd0\xb8\xd1\x81\xd1\x82\xd0\xbe\xd1\x80\xd1\x88\xd0\xbd\xd0\xb0\n"
            "\xe2\x80\xa2 EQ \xd1\x80\xd0\xb0\xd0\xb1\xd0\xbe\xd1\x82\xd0\xb0\xd0\xb5\xd1\x82 \xd0\xb8 \xd0\xb2 Rage Mode, \xd1\x82\xd0\xbe\xd1\x87\xd0\xba\xd0\xb8 \xd0\xbe\xd1\x81\xd1\x82\xd0\xb0\xd1\x8e\xd1\x82\xd1\x81\xd1\x8f \xd0\xb4\xd0\xbe\xd1\x81\xd1\x82\xd1\x83\xd0\xbf\xd0\xbd\xd1\x8b\n\n"
            "\xd0\x93\xd0\x9e\xd0\xa0\xd0\xaf\xd0\xa7\xd0\x98\xd0\x95 \xd0\x9a\xd0\x9b\xd0\x90\xd0\x92\xd0\x98\xd0\xa8\xd0\x98\n"
            "\xe2\x80\xa2 Ctrl+Z / Ctrl+Shift+Z \xe2\x80\x94 Undo / Redo\n"
            "\xe2\x80\xa2 Esc \xe2\x80\x94 \xd1\x81\xd0\xbd\xd1\x8f\xd1\x82\xd1\x8c \xd0\xb2\xd1\x8b\xd0\xb4\xd0\xb5\xd0\xbb\xd0\xb5\xd0\xbd\xd0\xb8\xd0\xb5 / \xd0\xb8\xd0\xbd\xd1\x81\xd1\x82\xd1\x80\xd1\x83\xd0\xbc\xd0\xb5\xd0\xbd\xd1\x82\n\n"
            "\xd0\x9a\xd0\xbb\xd0\xb8\xd0\xba\xd0\xbd\xd0\xb8 \xd0\xb2 \xd0\xbb\xd1\x8e\xd0\xb1\xd0\xbe\xd0\xbc \xd0\xbc\xd0\xb5\xd1\x81\xd1\x82\xd0\xb5, \xd1\x87\xd1\x82\xd0\xbe\xd0\xb1\xd1\x8b \xd0\xb7\xd0\xb0\xd0\xba\xd1\x80\xd1\x8b\xd1\x82\xd1\x8c.");

        g.setFont (Theme::font (15.0f));
        g.setColour (Theme::text);
        auto colL = r.removeFromLeft (r.getWidth() / 2).reduced (0, 0);
        g.drawFittedText (left, colL, juce::Justification::topLeft, 40, 1.0f);
        g.drawFittedText (right, r.withTrimmedLeft (20), juce::Justification::topLeft, 40, 1.0f);
    }
}
