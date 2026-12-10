#include "TopBar.h"

namespace uhud::gui
{
    RageButton::RageButton() : juce::Button ("Rage")
    {
        setTooltip (UTF8 ("Rage Mode: EQ \xe2\x86\x92 \xd0\xb4\xd0\xb8\xd1\x81\xd1\x82\xd0\xbe\xd1\x80\xd1\x88\xd0\xb5\xd0\xbd"));
        startTimerHz (30);
    }

    void RageButton::setActive (bool a)
    {
        active = a;
        setToggleState (a, juce::dontSendNotification);
        repaint();
    }

    void RageButton::timerCallback()
    {
        pulse += active ? 0.25f : 0.12f;
        if (pulse > juce::MathConstants<float>::twoPi) pulse -= juce::MathConstants<float>::twoPi;
        // idle: a slow breathing pulse at 15 fps is enough
        if (active || ++idleTick % 2 == 0) repaint();
    }

    void RageButton::paintButton (juce::Graphics& g, bool over, bool down)
    {
        using namespace juce;
        auto r = getLocalBounds().toFloat().reduced (3.0f);
        const float rad = r.getHeight() * 0.5f;
        const float p = 0.5f + 0.5f * std::sin (pulse);

        if (active)
        {
            // glowing red pill, jittering slightly
            for (int i = 4; i >= 1; --i)
            {
                g.setColour (Theme::red.withAlpha (0.08f * (float) i * (0.6f + 0.4f * p)));
                g.fillRoundedRectangle (r.expanded ((float) (5 - i) * 1.5f), rad + (float) (5 - i));
            }
            ColourGradient grad (Theme::redHi, r.getX(), r.getY(), Colour (0xffc4001f), r.getRight(), r.getBottom(), false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (r, rad);
            g.setColour (Colours::white.withAlpha (0.85f));
            g.drawRoundedRectangle (r, rad, 1.5f);
        }
        else
        {
            g.setColour (Theme::purple.withAlpha (over ? 0.22f : 0.10f + 0.06f * p));
            g.fillRoundedRectangle (r, rad);
            ColourGradient grad (Theme::purpleHi, r.getX(), r.getY(), Colour (0xffff3fa0), r.getRight(), r.getBottom(), false);
            g.setGradientFill (grad);
            g.drawRoundedRectangle (r, rad, 2.0f);
        }
        if (down) { g.setColour (Colours::black.withAlpha (0.2f)); g.fillRoundedRectangle (r, rad); }

        auto content = r.reduced (14.0f, 0.0f);
        auto iconArea = content.removeFromLeft (18.0f);
        g.setColour (Colours::white);
        g.fillPath (IconButton::makeIcon (IconButton::Icon::Bolt, iconArea.withSizeKeepingCentre (14.0f, 18.0f)));
        g.setFont (Theme::font (13.5f, true));
        auto textOffset = active ? Point<float> ((float) Random::getSystemRandom().nextInt (3) - 1.0f, 0.0f) : Point<float>();
        g.drawFittedText (UTF8 ("\xd0\x9c\xd0\x9e\xd0\xa0\xd0\x93\xd0\x9d\xd0\xa3\xd0\xa2\xd0\xac \xd0\xa1\xd0\x9e \xd0\x92\xd0\xa1\xd0\x95\xd0\x99 \xd0\xa1\xd0\x98\xd0\x9b\xd0\xab"),
                          content.translated (textOffset.x + 4.0f, 0).toNearestInt(), Justification::centred, 1);
    }

    // ============================================================================================
    TopBar::TopBar()
    {
        for (auto* c : std::initializer_list<juce::Component*> { &undoButton, &redoButton, &abButton, &copyButton, &prevButton,
                                                                 &nextButton, &presetButton, &helpButton, &settingsButton,
                                                                 &fullscreenButton, &rageButton, &artistButton })
            addAndMakeVisible (c);

        undoButton.setTooltip ("Undo (Ctrl+Z)");
        redoButton.setTooltip ("Redo (Ctrl+Shift+Z)");
        abButton.setTooltip ("A/B comparison: switch between two settings");
        copyButton.setTooltip ("Copy the current setting to the other A/B slot");
        presetButton.setTooltip ("Preset browser");
        settingsButton.setTooltip ("Settings");
        fullscreenButton.setTooltip ("Fullscreen");
        helpButton.setTooltip ("Help");

        undoButton.onClick       = [this] { if (onUndo) onUndo(); };
        redoButton.onClick       = [this] { if (onRedo) onRedo(); };
        abButton.onClick         = [this] { if (onAB) onAB(); };
        copyButton.onClick       = [this] { if (onCopy) onCopy(); };
        prevButton.onClick       = [this] { if (onPrev) onPrev(); };
        nextButton.onClick       = [this] { if (onNext) onNext(); };
        presetButton.onClick     = [this] { if (onPresetMenu) onPresetMenu(); };
        helpButton.onClick       = [this] { if (onHelp) onHelp(); };
        settingsButton.onClick   = [this] { if (onSettings) onSettings(); };
        fullscreenButton.onClick = [this] { if (onFullscreen) onFullscreen(); };
        rageButton.onClick       = [this] { if (onRage) onRage(); };
        artistButton.onClick     = [this] { if (onArtist) onArtist(); };

        for (auto* b : { &abButton, &copyButton, &helpButton })
        {
            b->setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        }
        presetButton.setColour (juce::TextButton::buttonColourId, Theme::bg0);
    }

    void TopBar::paint (juce::Graphics& g)
    {
        using namespace juce;
        auto r = getLocalBounds().toFloat();
        ColourGradient bg (Theme::panel, 0, 0, Theme::bg1, 0, r.getBottom(), false);
        g.setGradientFill (bg);
        g.fillRoundedRectangle (r.reduced (6.0f, 4.0f), 12.0f);
        g.setColour (Theme::border.withAlpha (0.7f));
        g.drawRoundedRectangle (r.reduced (6.0f, 4.0f), 12.0f, 1.0f);

        // logo glyph: stylised waveform
        auto lr = logoArea.toFloat();
        auto glyph = lr.removeFromLeft (34.0f).reduced (2.0f, 8.0f);
        Path w;
        const float heights[] { 0.25f, 0.55f, 0.9f, 0.45f, 1.0f, 0.6f, 0.3f, 0.75f, 0.4f };
        const int nBars = (int) std::size (heights);
        for (int i = 0; i < nBars; ++i)
        {
            const float x = glyph.getX() + glyph.getWidth() * (float) i / (float) (nBars - 1);
            const float h = glyph.getHeight() * heights[i] * 0.5f;
            w.startNewSubPath (x, glyph.getCentreY() - h);
            w.lineTo (x, glyph.getCentreY() + h);
        }
        ColourGradient lg (Theme::purpleHi, glyph.getX(), 0, Colour (0xff7a3cff), glyph.getRight(), 0, false);
        g.setGradientFill (lg);
        g.strokePath (w, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));

        lr.removeFromLeft (8.0f);
        g.setColour (Theme::text);
        g.setFont (Theme::font (24.0f));
        const String name ("Uhudshaizer");
        auto nameArea = lr.removeFromLeft (150.0f);
        g.drawText (name, nameArea, Justification::centredLeft);

        auto pill = lr.removeFromLeft (42.0f).withSizeKeepingCentre (40.0f, 22.0f);
        g.setColour (Theme::purple);
        g.drawRoundedRectangle (pill, 6.0f, 1.3f);
        g.setFont (Theme::font (13.0f));
        g.setColour (Theme::purpleHi);
        g.drawText ("Pro", pill, Justification::centred);

        // separators
        g.setColour (Theme::border);
        g.fillRect (Rectangle<float> ((float) redoButton.getRight() + 8.0f, 18.0f, 1.0f, r.getHeight() - 36.0f));
    }

    juce::Path ArtistButton::micIcon (juce::Rectangle<float> r)
    {
        juce::Path p;
        const float w = r.getWidth(), h = r.getHeight();
        const float cx = r.getCentreX();
        // capsule
        p.addRoundedRectangle (cx - w * 0.2f, r.getY(), w * 0.4f, h * 0.58f, w * 0.2f);
        // cradle
        juce::Path cradle;
        cradle.addCentredArc (cx, r.getY() + h * 0.36f, w * 0.34f, h * 0.3f, 0.0f,
                              juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi * 3.0f, true);
        juce::PathStrokeType (w * 0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (cradle, cradle);
        p.addPath (cradle);
        // stem + base
        p.addRectangle (cx - w * 0.045f, r.getY() + h * 0.66f, w * 0.09f, h * 0.2f);
        p.addRoundedRectangle (cx - w * 0.25f, r.getY() + h * 0.86f, w * 0.5f, h * 0.1f, h * 0.05f);
        return p;
    }

    void ArtistButton::paintButton (juce::Graphics& g, bool over, bool down)
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f, 4.0f);
        const bool on = getToggleState();
        juce::ColourGradient grad (juce::Colour (0xffff4fa3), r.getX(), r.getY(), Theme::purple, r.getRight(), r.getBottom(), false);
        g.setGradientFill (grad);
        g.setOpacity (down ? 0.75f : over || on ? 1.0f : 0.88f);
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setOpacity (1.0f);
        if (over || on)
        {
            g.setColour (juce::Colours::white.withAlpha (on ? 0.9f : 0.5f));
            g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f, 1.2f);
        }
        auto icon = r.reduced (10.0f, 5.0f).removeFromLeft (r.getHeight() * 0.62f);
        g.setColour (juce::Colours::white);
        g.fillPath (micIcon (icon));
        g.setFont (Theme::font (13.0f, true));
        g.drawText ("ARTIST", r.withTrimmedLeft (icon.getRight() - r.getX() + 4.0f).withTrimmedRight (8.0f), juce::Justification::centredLeft);
    }

    void TopBar::resized()
    {
        auto r = getLocalBounds().reduced (16, 10);
        logoArea = r.removeFromLeft (250);
        r.removeFromLeft (16);
        undoButton.setBounds (r.removeFromLeft (34));
        r.removeFromLeft (2);
        redoButton.setBounds (r.removeFromLeft (34));
        r.removeFromLeft (18);
        abButton.setBounds (r.removeFromLeft (58).reduced (0, 4));
        copyButton.setBounds (r.removeFromLeft (54).reduced (0, 4));
        r.removeFromLeft (14);

        auto right = r.removeFromRight (280);
        rageButton.setBounds (right.removeFromRight (264).reduced (0, 0));

        fullscreenButton.setBounds (r.removeFromRight (34));
        r.removeFromRight (4);
        settingsButton.setBounds (r.removeFromRight (34));
        r.removeFromRight (6);
        helpButton.setBounds (r.removeFromRight (56).reduced (0, 4));
        r.removeFromRight (8);
        artistButton.setBounds (r.removeFromRight (108));
        r.removeFromRight (12);

        prevButton.setBounds (r.removeFromLeft (30));
        nextButton.setBounds (r.removeFromRight (30));
        presetButton.setBounds (r.reduced (6, 3));
    }
}
