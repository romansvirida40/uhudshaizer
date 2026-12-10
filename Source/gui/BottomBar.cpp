#include "BottomBar.h"
#include "../core/Profile.h"

namespace uhud::gui
{
    BottomBar::BottomBar (UhudshaizerAudioProcessor& p) : processor (p)
    {
        modeBox.addItemList (processingModeNames(), 1);
        characterBox.addItemList (characterNames(), 1);
        oversamplingBox.addItemList (oversamplingNames(), 1);
        modeBox.setTooltip ("Processing mode: Zero Latency / Natural Phase / Linear Phase");
        characterBox.setTooltip ("Character: Clean / Subtle / Warm saturation");
        oversamplingBox.setTooltip ("Oversampling of the non-linear stage (character + Rage)");

        for (auto* c : { &modeBox, &characterBox, &oversamplingBox })
            addAndMakeVisible (c);

        for (auto* s : { &outGain, &outPan, &width, &mix })
        {
            s->setSliderStyle (juce::Slider::LinearBar);   // compact value bar, drag or type a value
            s->setTextBoxStyle (juce::Slider::TextBoxAbove, false, 70, 20);
            s->setTextBoxIsEditable (true);
            addAndMakeVisible (s);
        }
        outGain.setDoubleClickReturnValue (true, 0.0);
        outPan.setDoubleClickReturnValue (true, 0.0);
        width.setDoubleClickReturnValue (true, 100.0);
        mix.setDoubleClickReturnValue (true, 100.0);
        outGain.setTooltip ("Output gain");
        outPan.setTooltip ("Output pan / balance");
        width.setTooltip ("Stereo width: 0 % mono, 100 % unchanged, 200 % extra wide");
        mix.setTooltip ("Mix: blend the processed signal with the original (latency compensated)");

        deltaButton.setTooltip ("Delta: hear only what Uhudshaizer adds or removes");
        deltaButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffffb21f));
        for (auto* b : { &phaseButton, &autoGainButton, &deltaButton })
        {
            b->setClickingTogglesState (true);
            addAndMakeVisible (b);
        }
        phaseButton.setTooltip ("Phase invert");
        autoGainButton.setTooltip ("Auto Gain: compensates the loudness change of the EQ curve");
        bypassButton.setClickingTogglesState (true);
        bypassButton.setTooltip ("Global bypass (latency compensated)");
        addAndMakeVisible (bypassButton);

        addAndMakeVisible (midiButton);
        addAndMakeVisible (analyzerButton);
        midiButton.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        analyzerButton.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        midiButton.onClick = [this] { showMidiMenu(); };
        analyzerButton.onClick = [this] { showAnalyzerMenu (processor, &analyzerButton, [this] { updateAnalyzerText(); }); };

        for (auto* l : { &latencyLabel, &inLabel, &outLabel })
        {
            l->setFont (Theme::font (13.0f));
            l->setColour (juce::Label::textColourId, Theme::textDim);
            l->setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (l);
        }

        auto& s = processor.apvts;
        modeAtt      = std::make_unique<ComboAtt> (s, ID::procMode, modeBox);
        characterAtt = std::make_unique<ComboAtt> (s, ID::character, characterBox);
        osAtt        = std::make_unique<ComboAtt> (s, ID::oversampling, oversamplingBox);
        gainAtt      = std::make_unique<SliderAtt> (s, ID::outputGain, outGain);
        panAtt       = std::make_unique<SliderAtt> (s, ID::outputPan, outPan);
        widthAtt     = std::make_unique<SliderAtt> (s, ID::width, width);
        mixAtt       = std::make_unique<SliderAtt> (s, ID::mix, mix);
        deltaAtt     = std::make_unique<ButtonAtt> (s, ID::delta, deltaButton);
        phaseAtt     = std::make_unique<ButtonAtt> (s, ID::phaseInvert, phaseButton);
        autoAtt      = std::make_unique<ButtonAtt> (s, ID::autoGain, autoGainButton);
        bypassAtt    = std::make_unique<ButtonAtt> (s, ID::globalBypass, bypassButton);

        updateAnalyzerText();
    }

    void BottomBar::updateAnalyzerText()
    {
        const auto& a = processor.analyzer.settings;
        juce::StringArray parts;
        if (a.showPre) parts.add ("Pre");
        if (a.showPost) parts.add ("Post");
        if (a.showSidechain) parts.add ("SC");
        const int v = processor.analyzerChannelView.load();
        if (v == 1) parts.add ("Mid");
        if (v == 2) parts.add ("Side");
        analyzerButton.setButtonText ("Analyzer: " + (a.enabled && ! parts.isEmpty() ? parts.joinIntoString ("+") : juce::String ("Off")));
    }

    void BottomBar::showAnalyzerMenu (UhudshaizerAudioProcessor& p, juce::Component* target, std::function<void()> onChange)
    {
        using namespace juce;
        auto& a = p.analyzer.settings;
        PopupMenu m, res, speed, tilt;
        auto changed = [onChange] { if (onChange) onChange(); };
        m.addItem ("Analyzer on", true, a.enabled, [&a, changed] { a.enabled = ! a.enabled; changed(); });
        m.addSeparator();
        m.addItem ("Pre-EQ", true, a.showPre, [&a, changed] { a.showPre = ! a.showPre; changed(); });
        m.addItem ("Post-EQ", true, a.showPost, [&a, changed] { a.showPost = ! a.showPost; changed(); });
        m.addItem ("External sidechain", true, a.showSidechain, [&a, changed] { a.showSidechain = ! a.showSidechain; changed(); });
        m.addSeparator();
        const char* resNames[] { "Low (2048)", "Medium (4096)", "High (8192)", "Maximum (16384)" };
        for (int i = 0; i < 4; ++i) res.addItem (resNames[i], true, a.resolution == i, [&a, i, changed] { a.resolution = i; changed(); });
        const char* speedNames[] { "Very slow", "Slow", "Medium", "Fast", "Very fast" };
        for (int i = 0; i < 5; ++i) speed.addItem (speedNames[i], true, a.speed == i, [&a, i, changed] { a.speed = i; changed(); });
        for (float t : { 0.0f, 1.5f, 3.0f, 4.5f, 6.0f })
            tilt.addItem (String (t, 1) + " dB/oct", true, std::abs (a.tiltDbPerOct - t) < 0.01f, [&a, t, changed] { a.tiltDbPerOct = t; changed(); });
        PopupMenu view;
        const int v = p.analyzerChannelView.load();
        const char* viewNames[] { "Stereo (L+R)", "Mid", "Side" };
        for (int i = 0; i < 3; ++i)
            view.addItem (viewNames[i], true, v == i, [&p, i, changed] { p.analyzerChannelView.store (i); changed(); });
        m.addSubMenu ("Channel", view);
        m.addSubMenu ("Resolution", res);
        m.addSubMenu ("Speed", speed);
        m.addSubMenu ("Tilt", tilt);
        m.addItem ("Freeze", true, a.freeze, [&a, changed] { a.freeze = ! a.freeze; changed(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (target));
    }

    void BottomBar::showMidiMenu()
    {
        using namespace juce;
        auto& ml = processor.midiLearn;
        PopupMenu m, list;
        m.addItem (ml.isLearnModeEnabled() ? "Stop MIDI Learn" : "Start MIDI Learn (click a knob, then move a CC)", [&ml, this]
        {
            ml.setLearnModeEnabled (! ml.isLearnModeEnabled());
            midiButton.setToggleState (ml.isLearnModeEnabled(), dontSendNotification);
        });
        for (auto* id : { ID::outputGain.toRawUTF8(), ID::outputPan.toRawUTF8(), ID::rageAmount.toRawUTF8(), ID::rageMix.toRawUTF8() })
            if (auto* param = processor.apvts.getParameter (id))
                m.addItem ("Learn: " + param->getName (30), [&ml, param] { ml.armLearn (param->getParameterIndex()); });
        m.addSeparator();
        auto& params = processor.getParameters();
        for (auto [cc, idx] : ml.getMappings())
            list.addItem ("CC " + String (cc) + "  ->  " + params[idx]->getName (40) + "   (click to remove)",
                          [&ml, idx = idx] { ml.clearParameter (idx); });
        m.addSubMenu ("Mappings", list, ! ml.getMappings().empty());
        m.addItem ("Clear all mappings", [&ml] { ml.clearAll(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&midiButton));
    }

    void BottomBar::refresh (float outputDb)
    {
    UHUD_PROF (2);
        outDb = outputDb;
        auto toDb = [] (float& smoothed, float peak)
        {
            const float db = juce::Decibels::gainToDecibels (peak, -100.0f);
            smoothed = db > smoothed ? db : smoothed - 0.8f;
        };
        toDb (inDb, juce::jmax (processor.inputPeak[0].exchange (0.0f), processor.inputPeak[1].exchange (0.0f)));

        auto fmt = [] (float db) { return db <= -99.0f ? juce::String ("-inf") : juce::String (db, 1); };
        inLabel.setText ("In: " + fmt (inDb) + " dB", juce::dontSendNotification);
        outLabel.setText ("Out: " + fmt (outDb) + " dB", juce::dontSendNotification);
        outLabel.setTooltip ("Latency: " + juce::String (processor.getLatencySamples()) + " samples");

        const bool learning = processor.midiLearn.isLearnModeEnabled();
        midiButton.setToggleState (learning, juce::dontSendNotification);
        if (processor.midiLearn.getLearnTarget() >= 0)
            midiButton.setButtonText ("Move a CC...");
        else
            midiButton.setButtonText ("MIDI Learn");
    }

    void BottomBar::paint (juce::Graphics& g)
    {
        using namespace juce;
        auto r = getLocalBounds().toFloat().reduced (6.0f, 2.0f);
        g.setColour (Theme::bg1);
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (Theme::border.withAlpha (0.6f));
        g.drawRoundedRectangle (r, 10.0f, 1.0f);

        // group dividers
        g.setColour (Theme::border);
        for (auto* grp : { &groupProcessing, &groupOutput, &groupListen })
            g.fillRect ((float) grp->getX() - 6.0f, r.getY() + 9.0f, 1.0f, r.getHeight() - 18.0f);

        g.setFont (Theme::font (10.0f, true));
        g.setColour (Theme::textDim);
        const std::pair<Slider*, const char*> caps[] { { &outGain, "OUT" }, { &outPan, "PAN" }, { &width, "WIDTH" }, { &mix, "MIX" } };
        for (auto& [s, t] : caps)
            g.drawText (t, s->getBounds().withWidth (34).translated (-36, 0), Justification::centredRight);
    }

    void BottomBar::resized()
    {
        auto r = getLocalBounds().reduced (14, 6);
        midiButton.setBounds (r.removeFromLeft (96));
        r.removeFromLeft (4);
        analyzerButton.setBounds (r.removeFromLeft (164));
        r.removeFromLeft (14);

        groupProcessing = r.removeFromLeft (124 + 4 + 74 + 4 + 52);
        auto gp = groupProcessing;
        modeBox.setBounds (gp.removeFromLeft (124));
        gp.removeFromLeft (4);
        characterBox.setBounds (gp.removeFromLeft (74));
        gp.removeFromLeft (4);
        oversamplingBox.setBounds (gp);
        r.removeFromLeft (14);

        groupOutput = r.removeFromLeft (4 * (36 + 66) + 6 + 26 + 4 + 48);
        auto go = groupOutput;
        for (auto* s : { &outGain, &outPan, &width, &mix })
        {
            go.removeFromLeft (36);
            s->setBounds (go.removeFromLeft (66).reduced (0, 3));
        }
        go.removeFromLeft (6);
        phaseButton.setBounds (go.removeFromLeft (26));
        go.removeFromLeft (4);
        autoGainButton.setBounds (go);
        r.removeFromLeft (14);

        groupListen = r.removeFromLeft (60 + 4 + 28);
        auto gl = groupListen;
        deltaButton.setBounds (gl.removeFromLeft (60));
        gl.removeFromLeft (4);
        bypassButton.setBounds (gl);
        r.removeFromLeft (8);

        outLabel.setBounds (r.removeFromBottom (r.getHeight() / 2));
        inLabel.setBounds (r);
        latencyLabel.setVisible (false);
    }
}
