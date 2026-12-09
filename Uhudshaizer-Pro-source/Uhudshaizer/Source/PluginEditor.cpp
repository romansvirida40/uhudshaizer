#include "PluginEditor.h"

using namespace uhud;
using namespace uhud::gui;

void UhudshaizerAudioProcessorEditor::MainView::paint (juce::Graphics& g)
{
    juce::ColourGradient bg (Theme::bg0, 0, 0, juce::Colour (0xff0a0612), 0, (float) getHeight(), false);
    g.setGradientFill (bg);
    g.fillAll();
}

UhudshaizerAudioProcessorEditor::UhudshaizerAudioProcessorEditor (UhudshaizerAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p),
      graph (p, rageRenderer), bandPanel (p), bottomBar (p), rageBar (p.apvts),
      matchPanel (p), instancePanel (p)
{
    setLookAndFeel (&lnf);

    addAndMakeVisible (main);
    for (auto* c : std::initializer_list<juce::Component*> { &topBar, &graph, &bandPanel, &bottomBar })
        main.addAndMakeVisible (c);
    main.addChildComponent (rageBar);
    main.addChildComponent (matchPanel);
    main.addChildComponent (instancePanel);
    main.addChildComponent (help);
    main.addAndMakeVisible (glitch);

    // ---- wiring ----
    graph.onSelectionChanged = [this] (int b) { bandPanel.setBand (b); };
    bandPanel.onBandDeleted = [this] { graph.setSelectedBand (-1); };
    graph.onToggleMatchPanel = [this]
    {
        instancePanel.setVisible (false);
        matchPanel.setVisible (! matchPanel.isVisible());
        graph.setShowMatch (matchPanel.isVisible());
    };
    graph.onToggleInstancePanel = [this]
    {
        matchPanel.setVisible (false);
        graph.setShowMatch (false);
        instancePanel.setVisible (! instancePanel.isVisible());
    };
    matchPanel.onClose = [this] { graph.setShowMatch (false); };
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

    const float scale = (float) processor.uiSettings.getProperty ("scale", 1.0);
    setSize (juce::roundToInt (kBaseWidth * scale), juce::roundToInt (kBaseHeight * scale));

    setWantsKeyboardFocus (true);
    syncFromProcessor();
    lastFrameTime = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (60);
}

UhudshaizerAudioProcessorEditor::~UhudshaizerAudioProcessorEditor()
{
    stopTimer();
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
        processor.uiSettings.setProperty ("scale", scale, nullptr);
}

void UhudshaizerAudioProcessorEditor::layoutMain()
{
    topBar.setBounds (0, 0, kBaseWidth, 64);
    graph.setBounds (0, 64, kBaseWidth, 520);
    bandPanel.setBounds (0, 586, kBaseWidth, 150);
    bottomBar.setBounds (0, 736, kBaseWidth, 44);
    rageBar.setBounds (kBaseWidth / 2 - 330, 64 + 520 - 106, 660, 66);
    matchPanel.setBounds (kBaseWidth - 400, 112, 330, 370);
    instancePanel.setBounds (kBaseWidth - 400, 112, 330, 320);
    help.setBounds (0, 64, kBaseWidth, 672);
    glitch.setBounds (main.getLocalBounds());
}

void UhudshaizerAudioProcessorEditor::syncFromProcessor()
{
    topBar.setPresetName (processor.presets.getCurrentPresetName());
    topBar.setABState (processor.isStateB());
    topBar.setUndoRedoEnabled (processor.undoManager.canUndo(), processor.undoManager.canRedo());

    const bool rageOn = processor.apvts.getRawParameterValue (ID::rageOn)->load() > 0.5f;
    const int level = juce::jlimit (0, 2, (int) processor.apvts.getRawParameterValue (ID::rageLevel)->load());
    rageRenderer.setState (rageOn, level);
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

void UhudshaizerAudioProcessorEditor::advanceAnimation (double seconds)
{
    rageRenderer.tick (seconds);
    graph.refresh();
}

void UhudshaizerAudioProcessorEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = juce::jlimit (0.0, 0.1, (now - lastFrameTime) * 0.001);
    lastFrameTime = now;

    syncFromProcessor();
    rageRenderer.tick (dt);
    graph.refresh();
    bottomBar.refresh (graph.getOutputDb());

    // activation / level-change shake
    const float b = rageRenderer.getBurst();
    juce::Point<int> newShake;
    if (b > 0.05f && rageRenderer.isActive())
    {
        auto& r = juce::Random::getSystemRandom();
        const int amp = juce::roundToInt (b * (4.0f + 4.0f * (float) rageRenderer.getLevel()));
        newShake = { r.nextInt ({ -amp, amp + 1 }), r.nextInt ({ -amp, amp + 1 }) };
    }
    if (newShake != shake)
    {
        shake = newShake;
        const float scale = (float) getWidth() / (float) kBaseWidth;
        main.setTransform (juce::AffineTransform::scale (scale).translated ((float) shake.x, (float) shake.y));
    }

    if (rageRenderer.getBurst() > 0.0f || rageRenderer.isVisible())
        glitch.repaint();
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
    for (auto& n : names)
        m.addItem (n, true, n == current, [this, n] { processor.presets.loadPreset (n); });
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
    const bool collision = processor.uiSettings.getProperty ("collision", false);
    display.addItem ("Collision detection", true, collision, [this, collision] { processor.uiSettings.setProperty ("collision", ! collision, nullptr); });

    m.addSectionHeader ("Uhudshaizer Pro 1.0");
    m.addSubMenu ("Interface size", sizeMenu);
    m.addSubMenu ("Display", display);
    m.addItem ("Analyzer...", [this] { BottomBar::showAnalyzerMenu (processor, &topBar.getSettingsButton(), nullptr); });
    m.addSubMenu ("Linear Phase quality", lpMenu);
    m.addSeparator();
    m.addItem ("Reset all bands", [this]
    {
        processor.undoManager.beginNewTransaction ("Reset bands");
        for (int b = 0; b < kNumBands; ++b) processor.setBandParam (b, ID::used, 0.0f);
        graph.setSelectedBand (-1);
    });
    m.addItem ("Copy preset to clipboard", [this] { SystemClipboard::copyTextToClipboard (processor.presets.stateToString()); });
    m.addItem ("Paste preset from clipboard", [this] { processor.presets.stateFromString (SystemClipboard::getTextFromClipboard()); });
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&topBar.getSettingsButton()));
}
