#include "FloatingBandPanel.h"

namespace uhud::gui
{
    FloatingBandPanel::FloatingBandPanel (UhudshaizerAudioProcessor& p) : processor (p)
    {
        typeBox.addItemList (filterTypeNames(), 1);
        contentBox.addItemList (contentNames(), 1);
        contentBox.setTooltip ("Process all of the signal, only its transients (attacks) or only its sustain (body / tails)");
        slope.setSliderStyle (juce::Slider::LinearBar);
        slope.setTextBoxStyle (juce::Slider::TextBoxAbove, false, 90, 20);
        slope.setTextBoxIsEditable (true);
        slope.setDoubleClickReturnValue (true, 24.0);
        addAndMakeVisible (slope);
        stereoBox.addItemList (stereoModeNames(), 1);
        typeBox.setTooltip ("Filter shape. To remove lows choose \"Low Cut (High Pass)\"");
        slope.setTooltip ("Slope, continuous 6..96 dB/oct. Drag or type a value");
        stereoBox.setTooltip ("Stereo placement");

        for (auto* c : { &typeBox, &stereoBox, &contentBox })
            addAndMakeVisible (c);

        for (auto* s : { &freq, &gain, &q })
        {
            s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16);
            s->setTextBoxIsEditable (true);
            addAndMakeVisible (s);
        }
        gain.setDoubleClickReturnValue (true, 0.0);
        q.setDoubleClickReturnValue (true, 1.0);

        for (auto* b : { &dynButton, &scButton, &soloButton, &bypassButton })
        {
            b->setClickingTogglesState (true);
            addAndMakeVisible (b);
        }
        dynButton.setTooltip ("Dynamic EQ");
        scButton.setTooltip ("Dynamics triggered by the external sidechain input");
        soloButton.setTooltip ("Solo band");
        bypassButton.setTooltip ("Bypass band");
        dynButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffff7a3d));
        scButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffffa040));
        soloButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffffb21f));
        bypassButton.setColour (juce::TextButton::buttonOnColourId, Theme::red);

        addAndMakeVisible (deleteButton);
        deleteButton.onClick = [this] { if (onDelete) onDelete(); };
    }

    FloatingBandPanel::~FloatingBandPanel()
    {
        if (band >= 0)
            for (auto* s : { ID::type, ID::dynOn })
                processor.apvts.removeParameterListener (ID::band (band, s), this);
    }

    void FloatingBandPanel::setBand (int newBand)
    {
        if (newBand == band) return;
        if (band >= 0)
            for (auto* s : { ID::type, ID::dynOn })
                processor.apvts.removeParameterListener (ID::band (band, s), this);

        typeAtt.reset(); slopeAtt.reset(); stereoAtt.reset(); contentAtt.reset();
        freqAtt.reset(); gainAtt.reset(); qAtt.reset();
        dynAtt.reset(); scAtt.reset(); soloAtt.reset(); bypassAtt.reset();
        band = newBand;
        if (band < 0) return;

        auto& s = processor.apvts;
        typeAtt   = std::make_unique<ComboAtt> (s, ID::band (band, ID::type), typeBox);
        slopeAtt  = std::make_unique<SliderAtt> (s, ID::band (band, ID::slope), slope);
        contentAtt = std::make_unique<ComboAtt> (s, ID::band (band, ID::content), contentBox);
        stereoAtt = std::make_unique<ComboAtt> (s, ID::band (band, ID::stereo), stereoBox);
        freqAtt   = std::make_unique<SliderAtt> (s, ID::band (band, ID::freq), freq);
        gainAtt   = std::make_unique<SliderAtt> (s, ID::band (band, ID::gain), gain);
        qAtt      = std::make_unique<SliderAtt> (s, ID::band (band, ID::q), q);
        dynAtt    = std::make_unique<ButtonAtt> (s, ID::band (band, ID::dynOn), dynButton);
        scAtt     = std::make_unique<ButtonAtt> (s, ID::band (band, ID::sidechain), scButton);
        soloAtt   = std::make_unique<ButtonAtt> (s, ID::band (band, ID::solo), soloButton);
        bypassAtt = std::make_unique<ButtonAtt> (s, ID::band (band, ID::bypass), bypassButton);
        for (auto* id : { ID::type, ID::dynOn })
            s.addParameterListener (ID::band (band, id), this);

        const auto col = Theme::bandColour (band);
        for (auto* k : { &freq, &gain, &q })
            k->setColour (juce::Slider::rotarySliderFillColourId, col);

        // typed values: tell the editor so the whole selected group follows
        for (auto* sl : std::initializer_list<juce::Slider*> { &freq, &gain, &q })
        {
            auto original = sl->valueFromTextFunction;
            sl->valueFromTextFunction = [this, original] (const juce::String& t)
            {
                if (onUserTyped) onUserTyped();
                return original != nullptr ? original (t) : t.getDoubleValue();
            };
        }
        updateEnablement();
        repaint();
    }

    void FloatingBandPanel::parameterChanged (const juce::String&, float)
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<FloatingBandPanel> (this)]
        {
            if (safe != nullptr) safe->updateEnablement();
        });
    }

    void FloatingBandPanel::updateEnablement()
    {
        if (band < 0) return;
        const auto p = processor.readBandParams()[(size_t) band];
        gain.setEnabled (p.typeHasGain());
        slope.setEnabled (p.typeHasSlope());
        dynButton.setEnabled (p.typeHasGain());
        scButton.setEnabled (p.typeHasGain() && p.dynamic);
        repaint();
    }

    void FloatingBandPanel::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (Theme::bg0.withAlpha (0.94f));
        g.fillRoundedRectangle (r, 10.0f);
        const auto col = band >= 0 ? Theme::bandColour (band) : Theme::purple;
        g.setColour (col.withAlpha (0.8f));
        g.drawRoundedRectangle (r, 10.0f, 1.3f);

        g.setFont (Theme::font (11.0f));
        g.setColour (Theme::textDim);
        const std::pair<juce::Slider*, const char*> captions[] { { &freq, "FREQ" }, { &gain, "GAIN" }, { &q, "Q" } };
        for (auto& [s, t] : captions)
            g.drawText (t, s->getBounds().withY (s->getBottom() - 1).withHeight (12), juce::Justification::centred);

        if (groupSize > 1)
        {
            g.setColour (Theme::purpleHi);
            g.drawText (juce::String (groupSize) + " bands selected", getLocalBounds().reduced (10, 4).removeFromBottom (14),
                        juce::Justification::bottomRight);
        }
    }

    void FloatingBandPanel::resized()
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto knobs = r.removeFromLeft (192);
        const int kw = knobs.getWidth() / 3;
        for (auto* k : { &freq, &gain, &q })
            k->setBounds (knobs.removeFromLeft (kw).withTrimmedBottom (12));

        r.removeFromLeft (8);
        auto row1 = r.removeFromTop (28);
        typeBox.setBounds (row1.removeFromLeft (150));
        row1.removeFromLeft (4);
        contentBox.setBounds (row1.removeFromRight (90));
        row1.removeFromRight (4);
        slope.setBounds (row1.reduced (0, 2));
        r.removeFromTop (6);
        auto row2 = r.removeFromTop (28);
        stereoBox.setBounds (row2.removeFromLeft (84));
        row2.removeFromLeft (4);
        deleteButton.setBounds (row2.removeFromRight (28));
        row2.removeFromRight (4);
        const int bw = row2.getWidth() / 4;
        for (auto* b : { &dynButton, &scButton, &soloButton, &bypassButton })
            b->setBounds (row2.removeFromLeft (bw).reduced (1, 0));
    }
}
