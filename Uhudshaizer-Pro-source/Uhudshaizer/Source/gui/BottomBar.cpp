#include "BottomBar.h"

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

        for (auto* s : { &outGain, &outPan })
        {
            s->setSliderStyle (juce::Slider::LinearHorizontal);
            s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 62, 20);
            s->setTextBoxIsEditable (true);
            addAndMakeVisible (s);
        }
        outGain.setDoubleClickReturnValue (true, 0.0);
        outPan.setDoubleClickReturnValue (true, 0.0);
        outGain.setTooltip ("Output gain");
        outPan.setTooltip ("Output pan / balance");

        for (auto* b : { &phaseButton, &autoGainButton })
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
        for (auto* id : { ID::outputGain.toRawUTF8(), ID::outputPan.toRawUTF8(), ID::rageLevel.toRawUTF8(), ID::rageMix.toRawUTF8() })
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
        latencyLabel.setText ("Latency: " + juce::String (processor.getLatencySamples()) + " smp", juce::dontSendNotification);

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

        g.setFont (Theme::font (12.0f));
        g.setColour (Theme::textDim);
        g.drawText ("OUT", outGain.getBounds().withWidth (28).translated (-30, 0), Justification::centredRight);
        g.drawText ("PAN", outPan.getBounds().withWidth (28).translated (-30, 0), Justification::centredRight);
    }

    void BottomBar::resized()
    {
        auto r = getLocalBounds().reduced (16, 7);
        midiButton.setBounds (r.removeFromLeft (110));
        r.removeFromLeft (6);
        analyzerButton.setBounds (r.removeFromLeft (170));
        r.removeFromLeft (10);
        modeBox.setBounds (r.removeFromLeft (128));
        r.removeFromLeft (6);
        characterBox.setBounds (r.removeFromLeft (84));
        r.removeFromLeft (6);
        oversamplingBox.setBounds (r.removeFromLeft (58));
        r.removeFromLeft (40);
        outGain.setBounds (r.removeFromLeft (150));
        r.removeFromLeft (36);
        outPan.setBounds (r.removeFromLeft (130));
        r.removeFromLeft (8);
        phaseButton.setBounds (r.removeFromLeft (32));
        r.removeFromLeft (6);
        autoGainButton.setBounds (r.removeFromLeft (82));
        r.removeFromLeft (6);
        bypassButton.setBounds (r.removeFromLeft (30));

        outLabel.setBounds (r.removeFromRight (100));
        inLabel.setBounds (r.removeFromRight (92));
        latencyLabel.setBounds (r);
    }
}
