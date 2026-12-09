#include "SidePanels.h"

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
    InstancePanel::InstancePanel (UhudshaizerAudioProcessor& p) : FloatingPanel ("INSTANCES"), processor (p)
    {
        addAndMakeVisible (collisionToggle);
        collisionToggle.setToggleState ((bool) processor.uiSettings.getProperty ("collision", false), juce::dontSendNotification);
        collisionToggle.onClick = [this] { processor.uiSettings.setProperty ("collision", collisionToggle.getToggleState(), nullptr); };
    }

    InstancePanel::~InstancePanel() = default;

    void InstancePanel::visibilityChanged()
    {
        if (isVisible()) { rebuild(); startTimer (1500); }
        else stopTimer();
    }

    void InstancePanel::timerCallback()
    {
        const auto others = processor.registry->getOthers (processor.getInstanceId());
        bool same = others.size() == entries.size();
        for (size_t i = 0; same && i < others.size(); ++i)
            same = others[i].id == entries[i].id && others[i].name == entries[i].name;
        if (! same) rebuild();
    }

    void InstancePanel::rebuild()
    {
        rows.clear();
        refButtons.clear();
        entries = processor.registry->getOthers (processor.getInstanceId());

        for (auto& e : entries)
        {
            auto* b = rows.add (new juce::TextButton (e.name));
            b->setClickingTogglesState (true);
            b->setToggleState (e.id == overlayId, juce::dontSendNotification);
            b->setTooltip ("Show this instance's spectrum and EQ curve");
            const int id = e.id;
            b->onClick = [this, id, b]
            {
                overlayId = b->getToggleState() ? id : -1;
                for (auto* other : rows) if (other != b) other->setToggleState (false, juce::dontSendNotification);
                if (onOverlayChanged) onOverlayChanged (overlayId);
            };
            addAndMakeVisible (b);

            auto* rb = refButtons.add (new juce::TextButton ("Match ref"));
            rb->setTooltip ("Use as EQ Match reference");
            rb->onClick = [this, id]
            {
                InstanceRegistry::Entry entry;
                if (processor.registry->getEntry (id, entry) && ! entry.spectrum.empty())
                    processor.eqMatch.setReferenceSpectrum (entry.spectrum, entry.name);
            };
            addAndMakeVisible (rb);
        }
        if (overlayId >= 0 && std::none_of (entries.begin(), entries.end(), [this] (auto& e) { return e.id == overlayId; }))
        {
            overlayId = -1;
            if (onOverlayChanged) onOverlayChanged (-1);
        }
        resized();
        repaint();
    }

    void InstancePanel::paint (juce::Graphics& g)
    {
        FloatingPanel::paint (g);
        g.setFont (Theme::font (12.0f));
        g.setColour (Theme::textDim);
        auto r = content();
        g.drawText ("This instance: " + processor.getInstanceName(), r.removeFromTop (18), juce::Justification::centredLeft);
        if (entries.empty())
            g.drawFittedText ("No other Uhudshaizer instances in this project (or they run in a separate bridged process).",
                              r.withTrimmedTop (40).removeFromTop (60), juce::Justification::centredLeft, 3);
    }

    void InstancePanel::resized()
    {
        layoutClose();
        auto r = content();
        r.removeFromTop (20);
        collisionToggle.setBounds (r.removeFromTop (26));
        r.removeFromTop (8);
        for (int i = 0; i < rows.size(); ++i)
        {
            auto row = r.removeFromTop (28);
            refButtons[i]->setBounds (row.removeFromRight (84));
            row.removeFromRight (6);
            rows[i]->setBounds (row);
            r.removeFromTop (4);
        }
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
            "\xe2\x80\xa2 Instances \xe2\x80\x94 \xd1\x81\xd0\xbf\xd0\xb5\xd0\xba\xd1\x82\xd1\x80\xd1\x8b \xd0\xb4\xd1\x80\xd1\x83\xd0\xb3\xd0\xb8\xd1\x85 \xd1\x8d\xd0\xba\xd0\xb7\xd0\xb5\xd0\xbc\xd0\xbf\xd0\xbb\xd1\x8f\xd1\x80\xd0\xbe\xd0\xb2, Collision detection");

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
