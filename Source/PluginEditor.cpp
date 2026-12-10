#include "PluginEditor.h"
#include "core/Profile.h"

using namespace uhud;
using namespace uhud::gui;

void UhudshaizerAudioProcessorEditor::MainView::paint (juce::Graphics& g)
{
    // the gradient is rendered once and then only copied (it sits under every transparent child)
    if (! background.isValid() || background.getWidth() != getWidth() || background.getHeight() != getHeight())
    {
        background = juce::Image (juce::Image::RGB, juce::jmax (1, getWidth()), juce::jmax (1, getHeight()), false);
        juce::Graphics bg (background);
        bg.setGradientFill (juce::ColourGradient (Theme::bg0, 0, 0, juce::Colour (0xff0a0612), 0, (float) getHeight(), false));
        bg.fillAll();
    }
    g.drawImageAt (background, 0, 0);
}

UhudshaizerAudioProcessorEditor::UhudshaizerAudioProcessorEditor (UhudshaizerAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p),
      graph (p, rageRenderer), bandPanel (p), bottomBar (p), rageBar (p.apvts),
      matchPanel (p), instancePanel (p), assistPanel (p), detectPanel (p), artistPanel (p)
{
    setLookAndFeel (&lnf);

    addAndMakeVisible (main);
    for (auto* c : std::initializer_list<juce::Component*> { &topBar, &graph, &bandPanel, &bottomBar })
        main.addAndMakeVisible (c);
    main.addChildComponent (rageBar);
    main.addChildComponent (matchPanel);
    main.addChildComponent (instancePanel);
    main.addChildComponent (assistPanel);
    main.addChildComponent (detectPanel);
    main.addChildComponent (artistPanel);
    main.addChildComponent (help);
    main.addAndMakeVisible (glitch);

    // ---- wiring ----
    graph.onSelectionChanged = [this] (int b) { bandPanel.setBand (b); };
    bandPanel.onUserTyped = [this] { lastTypedEdit = juce::Time::getMillisecondCounterHiRes(); };
    graph.setOnUserTyped ([this] { lastTypedEdit = juce::Time::getMillisecondCounterHiRes(); });
    bandPanel.onBandDeleted = [this] { graph.setSelectedBand (-1); };
    graph.onToggleMatchPanel    = [this] { showPanel (&matchPanel); };
    graph.onToggleInstancePanel = [this] { showPanel (&instancePanel); };
    graph.onToggleAssistPanel   = [this] { showPanel (&assistPanel); };
    assistPanel.onResonancesChanged = [this] (std::vector<Analyzer::Peak> r) { graph.setResonances (std::move (r)); };
    assistPanel.onClose = [this] { showPanel (nullptr); };
    graph.onToggleDetectPanel = [this] { showPanel (&detectPanel); };
    topBar.onArtist = [this] { showPanel (&artistPanel); };
    artistPanel.onClose = [this] { showPanel (nullptr); };
    detectPanel.onClose = [this] { showPanel (nullptr); };
    detectPanel.onSuggestionsChanged = [this] (const std::vector<Detect::Suggestion>& list, int hi) { graph.setDetectSuggestions (list, hi); };
    graph.onDetectApply = [this] (int i) { detectPanel.applySuggestion (i); };
    graph.onDetectHover = [this] (int i) { detectPanel.setHighlight (i); };
    instancePanel.onClose = [this] { showPanel (nullptr); };
    matchPanel.onClose = [this] { showPanel (nullptr); };

    for (int b = 0; b < kNumBands; ++b)
        for (auto* sfx : { ID::freq, ID::gain, ID::q, ID::type })
            processor.apvts.addParameterListener (ID::band (b, sfx), this);
    syncLastBandValues();
    instancePanel.onOverlayChanged = [this] (int id) { graph.setOverlayInstance (id); };

    topBar.onUndo = [this] { processor.undoManager.undo(); };
    topBar.onRedo = [this] { processor.undoManager.redo(); };
    topBar.onAB   = [this] { processor.switchAB(); };
    topBar.onCopy = [this] { processor.copyCurrentToOther(); };
    topBar.onPrev = [this] { processor.presets.loadPrevious(); };
    topBar.onNext = [this] { processor.presets.loadNext(); };
    topBar.onPresetMenu = [this] { showPresetMenu(); };
    topBar.onHelp = [this] { help.setVisible (! help.isVisible()); help.toFront (false); };
    topBar.onSettings = [this] { showSettingsMenu(); };
    topBar.onFullscreen = [this] { toggleFullscreen(); };
    topBar.onRage = [this]
    {
        if (auto* param = processor.apvts.getParameter (ID::rageOn))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.0f : 1.0f);
            param->endChangeGesture();
        }
    };

    // ---- size / scaling ----
    setResizable (true, true);
    setResizeLimits (kBaseWidth / 2, kBaseHeight / 2, kBaseWidth * 3, kBaseHeight * 3);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) kBaseWidth / (double) kBaseHeight);

    // Opens big: about two thirds of the screen width (but never taller than ~85 % of it), unless the user
    // resized it before ("windowScale" is saved on resize; the old "scale" key from 1.2 is ignored on purpose).
    float scale = (float) processor.uiSettings.getProperty ("windowScale", 0.0);
    if (scale <= 0.0f)
    {
        scale = 1.0f;
        if (auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        {
            const auto area = display->userArea;
            scale = juce::jmin ((float) area.getWidth() * (2.0f / 3.0f) / (float) kBaseWidth,
                                (float) area.getHeight() * 0.85f / (float) kBaseHeight);
        }
        scale = juce::jlimit (0.6f, 2.5f, scale);
    }
    setSize (juce::roundToInt (kBaseWidth * scale), juce::roundToInt (kBaseHeight * scale));
    sizeInitialised = true;

    setWantsKeyboardFocus (true);
    syncFromProcessor();
    lastFrameTime = juce::Time::getMillisecondCounterHiRes();
    processor.analyzer.setUpdateRate (30);
    startTimerHz (30);      // the analyzer delivers 30 frames/s; more only burns CPU
}

UhudshaizerAudioProcessorEditor::~UhudshaizerAudioProcessorEditor()
{
    stopTimer();
    processor.analyzer.setUpdateRate (10);
    for (int b = 0; b < kNumBands; ++b)
        for (auto* sfx : { ID::freq, ID::gain, ID::q, ID::type })
            processor.apvts.removeParameterListener (ID::band (b, sfx), this);
    setLookAndFeel (nullptr);
}

void UhudshaizerAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg0);
}

void UhudshaizerAudioProcessorEditor::resized()
{
    const float scale = (float) getWidth() / (float) kBaseWidth;
    main.setBounds (0, 0, kBaseWidth, kBaseHeight);
    main.setTransform (juce::AffineTransform::scale (scale).translated ((float) shake.x, (float) shake.y));
    layoutMain();
    if (! fullscreen)
        if (sizeInitialised) processor.uiSettings.setProperty ("windowScale", scale, nullptr);
}

void UhudshaizerAudioProcessorEditor::layoutMain()
{
    topBar.setBounds (0, 0, kBaseWidth, 64);
    graph.setBounds (0, 64, kBaseWidth, 520);
    bandPanel.setBounds (0, 586, kBaseWidth, 150);
    bottomBar.setBounds (0, 736, kBaseWidth, 44);
    rageBar.setBounds (kBaseWidth / 2 - 330, 64 + 520 - 106, 660, 66);
    matchPanel.setBounds (kBaseWidth - 400, 112, 330, 370);
    instancePanel.setBounds (kBaseWidth - 470, 112, 400, 400);
    assistPanel.setBounds (kBaseWidth - 410, 112, 340, 380);
    detectPanel.setBounds (kBaseWidth - 470, 104, 400, 340);
    artistPanel.setBounds (kBaseWidth / 2 - 300, 90, 600, 420);
    help.setBounds (0, 64, kBaseWidth, 672);
    glitch.setBounds (main.getLocalBounds());
}

void UhudshaizerAudioProcessorEditor::syncFromProcessor()
{
    UHUD_PROF (3);
    topBar.setPresetName (processor.presets.getCurrentPresetName());
    topBar.setABState (processor.isStateB());
    topBar.setUndoRedoEnabled (processor.undoManager.canUndo(), processor.undoManager.canRedo());

    const bool rageOn = processor.apvts.getRawParameterValue (ID::rageOn)->load() > 0.5f;
    const float amount = processor.rageAmountNow.load();
    const int level = rageLevelForAmount (amount);
    rageRenderer.setState (rageOn, amount);
    rageBar.setDisplayedAmount (amount);
    topBar.setRageActive (rageOn);
    if (rageOn != lastRage)
    {
        rageBar.setVisible (rageOn);
        if (rageOn) rageBar.toFront (false);
        glitch.toFront (false);
        lastRage = rageOn;
    }
    lastLevel = level;
}

void UhudshaizerAudioProcessorEditor::showPanel (juce::Component* panel)
{
    // one side panel at a time; clicking the same button again closes it
    const bool wasVisible = panel != nullptr && panel->isVisible();
    for (juce::Component* p : { (juce::Component*) &matchPanel, (juce::Component*) &instancePanel, (juce::Component*) &assistPanel, (juce::Component*) &detectPanel, (juce::Component*) &artistPanel })
        p->setVisible (false);
    if (panel != nullptr && ! wasVisible)
    {
        panel->setVisible (true);
        panel->toFront (false);
        glitch.toFront (false);
    }
    graph.setShowMatch (matchPanel.isVisible());
    graph.setPanelButtonStates (matchPanel.isVisible(), assistPanel.isVisible(), instancePanel.isVisible(), detectPanel.isVisible());
    topBar.setArtistOpen (artistPanel.isVisible());
}

void UhudshaizerAudioProcessorEditor::syncLastBandValues()
{
    for (int b = 0; b < kNumBands; ++b)
    {
        lastFreq[(size_t) b] = processor.apvts.getRawParameterValue (ID::band (b, ID::freq))->load();
        lastGain[(size_t) b] = processor.apvts.getRawParameterValue (ID::band (b, ID::gain))->load();
        lastQ[(size_t) b]    = processor.apvts.getRawParameterValue (ID::band (b, ID::q))->load();
        lastType[(size_t) b] = processor.apvts.getRawParameterValue (ID::band (b, ID::type))->load();
    }
}

void UhudshaizerAudioProcessorEditor::parameterChanged (const juce::String& id, float value)
{
    if (! juce::MessageManager::getInstance()->isThisTheMessageThread() || linking)
        return;

    const int band = id.fromFirstOccurrenceOf ("b", false, false).getIntValue() - 1;
    const auto suffix = id.fromFirstOccurrenceOf ("_", false, false);
    if (! juce::isPositiveAndBelow (band, kNumBands)) return;

    const juce::ScopedValueSetter<bool> guard (linking, true);

    if (suffix == ID::type)
    {
        // switching a band into a cut filter: start at a decisive 24 dB/oct
        const auto oldType = (FilterType) (int) lastType[(size_t) band];
        const auto newType = (FilterType) (int) value;
        const bool wasCut = oldType == FilterType::HighPass || oldType == FilterType::LowPass;
        const bool isCut  = newType == FilterType::HighPass || newType == FilterType::LowPass;
        if (isCut && ! wasCut && processor.apvts.getRawParameterValue (ID::band (band, ID::slope))->load() < 13.0f)
            processor.setBandParam (band, ID::slope, 24.0f);
    }

    // a knob turned on one band of a selected group moves the whole group (relative).
    // Only for mouse gestures on the panels: presets, undo and automation never fan out.
    const bool typed = juce::Time::getMillisecondCounterHiRes() - lastTypedEdit < 250.0;
    const bool userGesture = juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown() || typed;
    if (userGesture && ! graph.isDragging() && graph.isSelected (band) && graph.getSelectionCount() > 1)
    {
        for (int b = 0; b < kNumBands; ++b)
        {
            if (b == band || ! graph.isSelected (b)) continue;
            if (processor.apvts.getRawParameterValue (ID::band (b, ID::used))->load() < 0.5f) continue;
            if (suffix == ID::freq && lastFreq[(size_t) band] > 0.0f)
                processor.setBandParam (b, ID::freq, juce::jlimit (10.0f, 30000.0f, lastFreq[(size_t) b] * value / lastFreq[(size_t) band]));
            else if (suffix == ID::gain)
                processor.setBandParam (b, ID::gain, juce::jlimit (-30.0f, 30.0f, lastGain[(size_t) b] + value - lastGain[(size_t) band]));
            else if (suffix == ID::q && lastQ[(size_t) band] > 0.0f)
                processor.setBandParam (b, ID::q, juce::jlimit (0.025f, 40.0f, lastQ[(size_t) b] * value / lastQ[(size_t) band]));
            else if (suffix == ID::type)
                processor.setBandParam (b, ID::type, value);
        }
    }
    syncLastBandValues();
}

void UhudshaizerAudioProcessorEditor::showAbout()
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Uhudshaizer Pro 1.4",
        UTF8 ("\xd0\x9f\xd0\xb0\xd1\x80\xd0\xb0\xd0\xbc\xd0\xb5\xd1\x82\xd1\x80\xd0\xb8\xd1\x87\xd0\xb5\xd1\x81\xd0\xba\xd0\xb8\xd0\xb9 \xd0\xb8 \xd0\xb4\xd0\xb8\xd0\xbd\xd0\xb0\xd0\xbc\xd0\xb8\xd1\x87\xd0\xb5\xd1\x81\xd0\xba\xd0\xb8\xd0\xb9 EQ") + "\n24 bands, Zero / Natural / Linear Phase, Spectral Dynamics, Assist, Rage Mode.\n\n"
        "VST3 / AU, built with JUCE " + juce::String (JUCE_MAJOR_VERSION) + "." + juce::String (JUCE_MINOR_VERSION) + ".", "OK", this);
}

void UhudshaizerAudioProcessorEditor::advanceAnimation (double seconds)
{
    rageRenderer.tick (seconds);
    graph.refresh();
}

void UhudshaizerAudioProcessorEditor::timerCallback()
{
    UHUD_PROF (0);
    if (! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        syncLastBandValues();   // keep up with automation / undo between gestures
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = juce::jlimit (0.0, 0.1, (now - lastFrameTime) * 0.001);
    lastFrameTime = now;

    syncFromProcessor();
    { UHUD_PROF (6); rageRenderer.tick (dt); }
    graph.refresh();
    bottomBar.refresh (graph.getOutputDb());

    // activation / level-change shake
    // bass energy (< 150 Hz) of the output drives shake / cracks in Rage Mode
    {
        if (rageRenderer.isActive())       // only Rage uses it
        {
            const auto& spec = processor.analyzer.getSpectrum (Analyzer::Post);
            static const int i0 = (int) std::ceil (Analyzer::frequencyToPoint (30.0f)), i1 = (int) Analyzer::frequencyToPoint (150.0f);
            float bass = -120.0f;
            for (int i = juce::jmax (0, i0); i <= juce::jmin (Analyzer::kDisplayPoints - 1, i1); ++i)
                bass = juce::jmax (bass, spec[(size_t) i] - processor.analyzer.settings.tiltDbPerOct * std::log2 (Analyzer::pointToFrequency (i) / 1000.0f));
            rageRenderer.setBassLevel (bass);
        }
    }

    const float b = juce::jmax (rageRenderer.getBurst(), rageRenderer.takeShake() * 0.6f);
    juce::Point<int> newShake;
    if (b > 0.05f && rageRenderer.isActive())
    {
        auto& r = juce::Random::getSystemRandom();
        const int amp = juce::roundToInt (b * (3.0f + 6.0f * rageRenderer.getAmount() / 100.0f));
        newShake = { r.nextInt ({ -amp, amp + 1 }), r.nextInt ({ -amp, amp + 1 }) };
    }
    if (newShake != shake)
    {
        shake = newShake;
        const float scale = (float) getWidth() / (float) kBaseWidth;
        main.setTransform (juce::AffineTransform::scale (scale).translated ((float) shake.x, (float) shake.y));
    }

    // the full-window glitch layer only needs redrawing while a burst runs or the glass changes;
    // otherwise it is repainted together with whatever lies under it (the graph animates on its own)
    {
        const float burst = rageRenderer.getBurst(), crack = rageRenderer.getCrackAmount();
        const bool crackMoved = std::abs (crack - lastCrack) > 0.01f || (crack <= 0.01f) != (lastCrack <= 0.01f);
        if (burst > 0.0f || glitchWasActive || crackMoved)
        {
            glitch.repaint();
            lastCrack = crack;
        }
        glitchWasActive = burst > 0.0f;
    }
}

bool UhudshaizerAudioProcessorEditor::keyPressed (const juce::KeyPress& k)
{
    const auto cmd = juce::ModifierKeys::commandModifier;
    if (k == juce::KeyPress ('z', cmd, 0))                                   { processor.undoManager.undo(); return true; }
    if (k == juce::KeyPress ('z', cmd | juce::ModifierKeys::shiftModifier, 0)
        || k == juce::KeyPress ('y', cmd, 0))                                { processor.undoManager.redo(); return true; }
    return graph.keyPressed (k);
}

void UhudshaizerAudioProcessorEditor::showPresetMenu()
{
    using namespace juce;
    PopupMenu m;
    const auto names = processor.presets.getPresetNames();
    const auto current = processor.presets.getCurrentPresetName();
    // grouped by the "Category - Name" prefix
    std::map<juce::String, PopupMenu> groups;
    for (auto& n : names)
    {
        if (n.contains (" - "))
            groups[n.upToFirstOccurrenceOf (" - ", false, false)].addItem (n.fromFirstOccurrenceOf (" - ", false, false), true, n == current,
                                                                           [this, n] { processor.presets.loadPreset (n); });
        else
            m.addItem (n, true, n == current, [this, n] { processor.presets.loadPreset (n); });
    }
    if (! groups.empty()) m.addSeparator();
    for (auto& [cat, sub] : groups)
        m.addSubMenu (cat, sub, true, nullptr, current.startsWith (cat + " - "));
    m.addSeparator();
    m.addItem ("Save preset as...", [this] { savePresetDialog(); });
    m.addItem ("Delete \"" + current + "\"", current != "Default Setting", false, [this, current]
    {
        processor.presets.deletePreset (current);
        processor.presets.loadDefault();
    });
    m.addSeparator();
    m.addItem ("Copy preset to clipboard", [this] { SystemClipboard::copyTextToClipboard (processor.presets.stateToString()); });
    m.addItem ("Paste preset from clipboard", [this] { processor.presets.stateFromString (SystemClipboard::getTextFromClipboard()); });
    m.addItem ("Open preset folder", [] { PresetManager::getPresetFolder().startAsProcess(); });
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&topBar.getPresetButton()));
}

void UhudshaizerAudioProcessorEditor::savePresetDialog()
{
    auto* w = new juce::AlertWindow ("Save preset", "Preset name:", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", processor.presets.getCurrentPresetName());
    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create (
        [this, safe = juce::Component::SafePointer<UhudshaizerAudioProcessorEditor> (this), w] (int result)
        {
            if (safe == nullptr || result != 1) return;
            processor.presets.savePreset (w->getTextEditorContents ("name"));
        }), true);
}

void UhudshaizerAudioProcessorEditor::setUiScale (float s)
{
    fullscreen = false;
    topBar.setFullscreen (false);
    setSize (juce::roundToInt (kBaseWidth * s), juce::roundToInt (kBaseHeight * s));
}

void UhudshaizerAudioProcessorEditor::toggleFullscreen()
{
    if (! fullscreen)
    {
        sizeBeforeFullscreen = getLocalBounds();
        if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
        {
            const auto area = d->userArea.reduced (10);
            const float s = juce::jmin ((float) area.getWidth() / kBaseWidth, (float) (area.getHeight() - 40) / kBaseHeight);
            fullscreen = true;
            setSize (juce::roundToInt (kBaseWidth * s), juce::roundToInt (kBaseHeight * s));
            if (auto* top = getTopLevelComponent(); top != nullptr && top != this)
                top->setTopLeftPosition (area.getX(), area.getY());
        }
    }
    else
    {
        fullscreen = false;
        setSize (sizeBeforeFullscreen.getWidth(), sizeBeforeFullscreen.getHeight());
    }
    topBar.setFullscreen (fullscreen);
}

void UhudshaizerAudioProcessorEditor::showSettingsMenu()
{
    using namespace juce;
    PopupMenu m, sizeMenu, lpMenu, display;
    const float currentScale = (float) getWidth() / (float) kBaseWidth;
    for (float s : { 0.75f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f })
        sizeMenu.addItem (String (roundToInt (s * 100)) + " %", true, std::abs (currentScale - s) < 0.02f, [this, s] { setUiScale (s); });

    const int lp = (int) processor.apvts.getRawParameterValue (ID::lpLength)->load();
    for (int i = 0; i < 3; ++i)
        lpMenu.addItem (linearPhaseLengthNames()[i], true, lp == i, [this, i]
        {
            if (auto* p = processor.apvts.getParameter (ID::lpLength)) p->setValueNotifyingHost (p->convertTo0to1 ((float) i));
        });

    const bool piano = processor.uiSettings.getProperty ("piano", true);
    display.addItem ("Piano display", true, piano, [this, piano]
    {
        processor.uiSettings.setProperty ("piano", ! piano, nullptr);
        graph.resized();
    });
    const bool floatingOn = processor.uiSettings.getProperty ("floating", true);
    display.addItem ("Floating band panel at the node", true, floatingOn, [this, floatingOn]
    {
        processor.uiSettings.setProperty ("floating", ! floatingOn, nullptr);
    });
    const bool collision = processor.uiSettings.getProperty ("collision", false);
    display.addItem ("Collision detection", true, collision, [this, collision] { processor.uiSettings.setProperty ("collision", ! collision, nullptr); });

    m.addSectionHeader ("Uhudshaizer Pro 1.4");
    PopupMenu bell;
    const int shape = (int) processor.apvts.getRawParameterValue (ID::bellShape)->load();
    for (int i = 0; i < 2; ++i)
        bell.addItem (bellShapeNames()[i], true, shape == i, [this, i]
        {
            if (auto* p = processor.apvts.getParameter (ID::bellShape)) p->setValueNotifyingHost (p->convertTo0to1 ((float) i));
        });
    m.addSubMenu ("Interface size", sizeMenu);
    m.addSubMenu ("Display", display);
    m.addItem ("Analyzer...", [this] { BottomBar::showAnalyzerMenu (processor, &topBar.getSettingsButton(), nullptr); });
    m.addSubMenu ("Linear Phase quality", lpMenu);
    m.addSubMenu ("Bell shape", bell);
    m.addSeparator();
    m.addItem ("Reset all bands", [this]
    {
        processor.undoManager.beginNewTransaction ("Reset bands");
        for (int b = 0; b < kNumBands; ++b) processor.setBandParam (b, ID::used, 0.0f);
        graph.setSelectedBand (-1);
    });
    m.addItem ("Sort bands by frequency", [this] { processor.sortBandsByFrequency(); graph.setSelectedBand (-1); });
    m.addItem ("Copy preset to clipboard", [this] { SystemClipboard::copyTextToClipboard (processor.presets.stateToString()); });
    m.addItem ("Paste preset from clipboard", [this] { processor.presets.stateFromString (SystemClipboard::getTextFromClipboard()); });
    m.addSeparator();
    m.addItem ("About Uhudshaizer", [this] { showAbout(); });
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&topBar.getSettingsButton()));
}
