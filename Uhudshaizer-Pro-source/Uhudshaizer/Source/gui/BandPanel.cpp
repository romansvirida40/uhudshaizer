#include "BandPanel.h"

namespace uhud::gui
{
    BandPanel::BandPanel (UhudshaizerAudioProcessor& p) : processor (p)
    {
        typeBox.addItemList (filterTypeNames(), 1);
        slopeBox.addItemList (slopeNames(), 1);
        stereoBox.addItemList (stereoModeNames(), 1);
        typeBox.setTooltip ("Filter type");
        slopeBox.setTooltip ("Slope (Low/High Pass, Notch, Band Pass)");
        stereoBox.setTooltip ("Stereo placement: Stereo / Left / Right / Mid / Side");

        for (auto* s : { &freq, &gain, &q, &range, &thresh, &attack, &release })
        {
            s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
            s->setTextBoxIsEditable (true);
            s->setDoubleClickReturnValue (false, 0.0);
            s->addMouseListener (this, false);
            addAndMakeVisible (s);
        }
        gain.setDoubleClickReturnValue (true, 0.0);
        q.setDoubleClickReturnValue (true, 1.0);
        range.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffff7a3d));
        thresh.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffff7a3d));
        attack.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xff2fe0ea));
        release.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xff2fe0ea));

        for (auto* b : { &dynButton, &spectralButton, &soloButton, &bypassButton })
        {
            b->setClickingTogglesState (true);
            addAndMakeVisible (b);
        }
        dynButton.setTooltip ("Dynamic EQ: the band gain follows the signal level");
        spectralButton.setTooltip ("Spectral Dynamics: only the frequencies inside the band that exceed the threshold are processed");
        soloButton.setTooltip ("Solo: listen to the band region");
        bypassButton.setTooltip ("Bypass this band");
        soloButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffffb21f));
        bypassButton.setColour (juce::TextButton::buttonOnColourId, Theme::red);
        spectralButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2fe0ea));
        dynButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffff7a3d));

        for (auto* c : { &typeBox, &slopeBox, &stereoBox })
            addAndMakeVisible (c);
        addAndMakeVisible (deleteButton);
        deleteButton.setTooltip ("Delete band (Del)");
        deleteButton.onClick = [this]
        {
            if (band < 0) return;
            processor.deleteBand (band);
            if (onBandDeleted) onBandDeleted();
        };

        setBand (-1);
    }

    BandPanel::~BandPanel()
    {
        if (band >= 0)
            for (auto* s : { ID::type, ID::dynOn, ID::spectral })
                processor.apvts.removeParameterListener (ID::band (band, s), this);
    }

    void BandPanel::setBand (int newBand)
    {
        if (band >= 0)
            for (auto* s : { ID::type, ID::dynOn, ID::spectral })
                processor.apvts.removeParameterListener (ID::band (band, s), this);

        typeAtt.reset(); slopeAtt.reset(); stereoAtt.reset();
        freqAtt.reset(); gainAtt.reset(); qAtt.reset(); rangeAtt.reset(); threshAtt.reset(); attackAtt.reset(); releaseAtt.reset();
        dynAtt.reset(); spectralAtt.reset(); soloAtt.reset(); bypassAtt.reset();

        band = newBand;
        const bool show = band >= 0;
        for (int i = 0; i < getNumChildComponents(); ++i)
            getChildComponent (i)->setVisible (show);

        if (show)
        {
            auto& s = processor.apvts;
            typeAtt   = std::make_unique<ComboAtt> (s, ID::band (band, ID::type), typeBox);
            slopeAtt  = std::make_unique<ComboAtt> (s, ID::band (band, ID::slope), slopeBox);
            stereoAtt = std::make_unique<ComboAtt> (s, ID::band (band, ID::stereo), stereoBox);
            freqAtt   = std::make_unique<SliderAtt> (s, ID::band (band, ID::freq), freq);
            gainAtt   = std::make_unique<SliderAtt> (s, ID::band (band, ID::gain), gain);
            qAtt      = std::make_unique<SliderAtt> (s, ID::band (band, ID::q), q);
            rangeAtt  = std::make_unique<SliderAtt> (s, ID::band (band, ID::dynRange), range);
            threshAtt = std::make_unique<SliderAtt> (s, ID::band (band, ID::threshold), thresh);
            attackAtt = std::make_unique<SliderAtt> (s, ID::band (band, ID::attack), attack);
            releaseAtt= std::make_unique<SliderAtt> (s, ID::band (band, ID::release), release);
            dynAtt      = std::make_unique<ButtonAtt> (s, ID::band (band, ID::dynOn), dynButton);
            spectralAtt = std::make_unique<ButtonAtt> (s, ID::band (band, ID::spectral), spectralButton);
            soloAtt     = std::make_unique<ButtonAtt> (s, ID::band (band, ID::solo), soloButton);
            bypassAtt   = std::make_unique<ButtonAtt> (s, ID::band (band, ID::bypass), bypassButton);

            for (auto* id : { ID::type, ID::dynOn, ID::spectral })
                s.addParameterListener (ID::band (band, id), this);

            const auto col = Theme::bandColour (band);
            for (auto* k : { &freq, &gain, &q })
                k->setColour (juce::Slider::rotarySliderFillColourId, col);
            updateEnablement();
        }
        repaint();
    }

    void BandPanel::parameterChanged (const juce::String&, float)
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<BandPanel> (this)]
        {
            if (safe != nullptr) safe->updateEnablement();
        });
    }

    void BandPanel::updateEnablement()
    {
        if (band < 0) return;
        const auto p = processor.readBandParams()[(size_t) band];
        gain.setEnabled (p.typeHasGain());
        slopeBox.setEnabled (p.typeHasSlope());
        dynButton.setEnabled (p.typeHasGain());
        const bool dyn = p.dynamic && p.typeHasGain();
        spectralButton.setEnabled (dyn);
        for (auto* k : { &range, &thresh, &attack, &release })
            k->setEnabled (dyn);
        repaint();
    }

    void BandPanel::mouseDown (const juce::MouseEvent& e)
    {
        // MIDI learn: clicking a knob while learn mode is on arms that parameter
        if (! processor.midiLearn.isLearnModeEnabled() || band < 0) return;
        const std::pair<juce::Slider*, const char*> map[] { { &freq, ID::freq }, { &gain, ID::gain }, { &q, ID::q },
                                                            { &range, ID::dynRange }, { &thresh, ID::threshold },
                                                            { &attack, ID::attack }, { &release, ID::release } };
        for (auto& [s, id] : map)
            if (e.eventComponent == s || s->isParentOf (e.eventComponent))
                if (auto* param = processor.apvts.getParameter (ID::band (band, id)))
                    processor.midiLearn.armLearn (param->getParameterIndex());
    }

    void BandPanel::paint (juce::Graphics& g)
    {
        using namespace juce;
        auto r = getLocalBounds().toFloat().reduced (6.0f, 2.0f);
        ColourGradient bg (Theme::panel, 0, r.getY(), Theme::bg1, 0, r.getBottom(), false);
        g.setGradientFill (bg);
        g.fillRoundedRectangle (r, 14.0f);
        g.setColour (Theme::purple.withAlpha (0.35f));
        g.drawRoundedRectangle (r, 14.0f, 1.2f);

        if (band < 0)
        {
            g.setColour (Theme::textDim);
            g.setFont (Theme::font (15.0f));
            g.drawText (UTF8 ("\xd0\x94\xd0\xb2\xd0\xbe\xd0\xb9\xd0\xbd\xd0\xbe\xd0\xb9 \xd0\xba\xd0\xbb\xd0\xb8\xd0\xba \xd0\xbf\xd0\xbe \xd0\xb3\xd1\x80\xd0\xb0\xd1\x84\xd0\xb8\xd0\xba\xd1\x83 \xe2\x80\x94 \xd1\x81\xd0\xbe\xd0\xb7\xd0\xb4\xd0\xb0\xd1\x82\xd1\x8c \xd0\xbf\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81\xd1\x83   \xc2\xb7   \xd0\xba\xd0\xbb\xd0\xb8\xd0\xba \xd0\xbf\xd0\xbe \xd1\x82\xd0\xbe\xd1\x87\xd0\xba\xd0\xb5 \xe2\x80\x94 \xd0\xb2\xd1\x8b\xd0\xb1\xd1\x80\xd0\xb0\xd1\x82\xd1\x8c"),
                        getLocalBounds(), Justification::centred);
            return;
        }

        const auto col = Theme::bandColour (band);
        // band badge
        auto badge = leftBlock.toFloat().removeFromTop (24.0f).withTrimmedLeft (4.0f);
        g.setColour (col);
        g.fillEllipse (badge.getX(), badge.getCentreY() - 6.0f, 12.0f, 12.0f);
        g.setColour (Theme::text);
        g.setFont (Theme::font (14.0f, true));
        g.drawText ("BAND " + String (band + 1), badge.withTrimmedLeft (20.0f), Justification::centredLeft);

        // separators
        g.setColour (Theme::border);
        for (auto x : { knobBlock.getX() - 8, dynBlock.getX() - 8, rightBlock.getX() - 8 })
            g.fillRect ((float) x, r.getY() + 16.0f, 1.0f, r.getHeight() - 32.0f);

        // knob captions
        g.setFont (Theme::font (13.0f));
        auto caption = [&] (Slider& s, const String& t)
        {
            g.setColour (s.isEnabled() ? Theme::text : Theme::textDim.withAlpha (0.5f));
            g.drawText (t, s.getBounds().withY (s.getBottom()).withHeight (16), Justification::centred);
        };
        caption (freq, "FREQ"); caption (gain, "GAIN"); caption (q, "Q");
        caption (range, "RANGE"); caption (thresh, "THRESHOLD"); caption (attack, "ATTACK"); caption (release, "RELEASE");
    }

    void BandPanel::layoutKnob (juce::Slider& s, juce::Rectangle<int> r)
    {
        s.setBounds (r.withTrimmedBottom (18));
    }

    void BandPanel::resized()
    {
        auto r = getLocalBounds().reduced (22, 12);
        leftBlock = r.removeFromLeft (220);
        r.removeFromLeft (16);
        knobBlock = r.removeFromLeft (300);
        r.removeFromLeft (16);
        rightBlock = r.removeFromRight (230);
        r.removeFromRight (16);
        dynBlock = r;

        auto lb = leftBlock;
        lb.removeFromTop (28);
        typeBox.setBounds (lb.removeFromTop (34));
        lb.removeFromTop (10);
        slopeBox.setBounds (lb.removeFromTop (34));

        auto kb = knobBlock;
        const int kw = kb.getWidth() / 3;
        layoutKnob (freq, kb.removeFromLeft (kw));
        layoutKnob (gain, kb.removeFromLeft (kw));
        layoutKnob (q, kb);

        auto db = dynBlock;
        auto toggles = db.removeFromLeft (104);
        toggles = toggles.withSizeKeepingCentre (100, 76);
        dynButton.setBounds (toggles.removeFromTop (34));
        toggles.removeFromTop (8);
        spectralButton.setBounds (toggles.removeFromTop (34));
        db.removeFromLeft (8);
        const int dw = db.getWidth() / 4;
        layoutKnob (range, db.removeFromLeft (dw).reduced (2, 6));
        layoutKnob (thresh, db.removeFromLeft (dw).reduced (2, 6));
        layoutKnob (attack, db.removeFromLeft (dw).reduced (2, 6));
        layoutKnob (release, db.reduced (2, 6));

        auto rb = rightBlock;
        rb.removeFromTop (6);
        auto row1 = rb.removeFromTop (34);
        deleteButton.setBounds (row1.removeFromRight (34));
        row1.removeFromRight (6);
        stereoBox.setBounds (row1);
        rb.removeFromTop (14);
        auto row2 = rb.removeFromTop (34);
        soloButton.setBounds (row2.removeFromLeft (row2.getWidth() / 2 - 4));
        row2.removeFromLeft (8);
        bypassButton.setBounds (row2);
    }
}
