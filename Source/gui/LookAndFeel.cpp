#include "LookAndFeel.h"

namespace uhud::gui
{
    juce::Colour Theme::bandColour (int band)
    {
        static const juce::uint32 colours[] {
            0xffa66bff, 0xff2fe0ea, 0xff3f80ff, 0xffffb21f, 0xffff4fa8, 0xff46f07c,
            0xffff7a3d, 0xff19d6a6, 0xffe043fb, 0xffc9ff3d, 0xff40c4ff, 0xffff6b6b,
            0xff8c9eff, 0xff64ffda, 0xffffd740, 0xffff80ab, 0xffb388ff, 0xff69f0ae,
            0xffffab40, 0xff18ffff, 0xffea80fc, 0xffeeff41, 0xff82b1ff, 0xffff8a80 };
        return juce::Colour (colours[(size_t) (band % 24)]);
    }

    juce::Font Theme::font (float height, bool bold)
    {
        juce::FontOptions o (height, bold ? juce::Font::bold : juce::Font::plain);
       #if JUCE_WINDOWS
        o = o.withName ("Segoe UI");
       #elif JUCE_MAC
        o = o.withName ("Helvetica Neue");
       #endif
        return juce::Font (o);
    }

    UhudLookAndFeel::UhudLookAndFeel()
    {
        using namespace juce;
        setColour (ResizableWindow::backgroundColourId, Theme::bg0);
        setColour (Slider::textBoxTextColourId, Theme::text);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (Slider::textBoxHighlightColourId, Theme::purple.withAlpha (0.4f));
        setColour (Label::textColourId, Theme::text);
        setColour (Label::textWhenEditingColourId, Theme::text);
        setColour (Label::backgroundWhenEditingColourId, Theme::panelHi);
        setColour (Label::outlineWhenEditingColourId, Theme::purple);
        setColour (TextEditor::backgroundColourId, Theme::panelHi);
        setColour (TextEditor::textColourId, Theme::text);
        setColour (TextEditor::highlightColourId, Theme::purple.withAlpha (0.4f));
        setColour (TextEditor::outlineColourId, Theme::border);
        setColour (TextEditor::focusedOutlineColourId, Theme::purple);
        setColour (CaretComponent::caretColourId, Theme::purpleHi);
        setColour (ComboBox::backgroundColourId, Theme::panelHi);
        setColour (ComboBox::textColourId, Theme::text);
        setColour (ComboBox::arrowColourId, Theme::textDim);
        setColour (ComboBox::outlineColourId, Theme::border);
        setColour (PopupMenu::backgroundColourId, Theme::panel);
        setColour (PopupMenu::textColourId, Theme::text);
        setColour (PopupMenu::highlightedBackgroundColourId, Theme::purple.withAlpha (0.25f));
        setColour (PopupMenu::highlightedTextColourId, Colours::white);
        setColour (TextButton::buttonColourId, Theme::panelHi);
        setColour (TextButton::buttonOnColourId, Theme::purple);
        setColour (TextButton::textColourOffId, Theme::text);
        setColour (TextButton::textColourOnId, Colours::white);
        setColour (ToggleButton::textColourId, Theme::text);
        setColour (ToggleButton::tickColourId, Theme::purple);
        setColour (TooltipWindow::backgroundColourId, Theme::panelHi);
        setColour (TooltipWindow::textColourId, Theme::text);
        setColour (ScrollBar::thumbColourId, Theme::purpleDim);
        setColour (ListBox::backgroundColourId, Theme::panel);
        setColour (AlertWindow::backgroundColourId, Theme::panel);
        setColour (AlertWindow::textColourId, Theme::text);
        setColour (AlertWindow::outlineColourId, Theme::border);
    }

    void UhudLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                            float startAngle, float endAngle, juce::Slider& s)
    {
        using namespace juce;
        const auto bounds = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
        const float radius = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float arcR = radius - 2.0f;
        const auto accent = s.findColour (Slider::rotarySliderFillColourId) == Colour()
                              ? Theme::purple : s.findColour (Slider::rotarySliderFillColourId);
        const auto angle = startAngle + pos * (endAngle - startAngle);
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const float zeroAngle = bipolar ? startAngle + (float) s.valueToProportionOfLength (0.0) * (endAngle - startAngle) : startAngle;

        // track
        Path track;
        track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (Theme::border);
        g.strokePath (track, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));

        // value arc with glow
        Path value;
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, jmin (zeroAngle, angle), jmax (zeroAngle, angle), true);
        g.setColour (accent.withAlpha (0.25f));
        g.strokePath (value, PathStrokeType (7.0f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (accent);
        g.strokePath (value, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));

        // knob body
        const float bodyR = arcR - 7.0f;
        ColourGradient body (Colour (0xff2a2638), centre.x, centre.y - bodyR, Colour (0xff0d0b14), centre.x, centre.y + bodyR, false);
        g.setGradientFill (body);
        g.fillEllipse (centre.x - bodyR, centre.y - bodyR, bodyR * 2, bodyR * 2);
        g.setColour (Colours::black.withAlpha (0.6f));
        g.drawEllipse (centre.x - bodyR, centre.y - bodyR, bodyR * 2, bodyR * 2, 1.0f);
        g.setColour (Colours::white.withAlpha (0.06f));
        g.drawEllipse (centre.x - bodyR + 1, centre.y - bodyR + 1, bodyR * 2 - 2, bodyR * 2 - 2, 1.0f);

        // pointer
        Path pointer;
        pointer.addRoundedRectangle (-1.5f, -bodyR + 3.0f, 3.0f, bodyR * 0.45f, 1.5f);
        g.setColour (Theme::text);
        g.fillPath (pointer, AffineTransform::rotation (angle).translated (centre));

        // tip dot on the arc
        const auto tip = centre.getPointOnCircumference (arcR, angle);
        g.setColour (accent.brighter (0.4f));
        g.fillEllipse (tip.x - 3.0f, tip.y - 3.0f, 6.0f, 6.0f);
    }

    void UhudLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                            juce::Slider::SliderStyle style, juce::Slider& s)
    {
        using namespace juce;
        if (style == Slider::LinearBar)
        {
            const auto box = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (0.5f);
            g.setColour (Theme::panelHi);
            g.fillRoundedRectangle (box, 5.0f);
            const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
            const float zeroX = bipolar ? (float) x + (float) s.valueToProportionOfLength (0.0) * (float) w : (float) x;
            g.setColour (Theme::purple.withAlpha (s.isEnabled() ? 0.45f : 0.15f));
            g.fillRoundedRectangle (Rectangle<float>::leftTopRightBottom (jmin (zeroX, pos), box.getY() + 1.0f,
                                                                          jmax (zeroX, pos), box.getBottom() - 1.0f), 4.0f);
            g.setColour (Theme::border);
            g.drawRoundedRectangle (box, 5.0f, 1.0f);
            return;
        }
        if (style != Slider::LinearHorizontal)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s);
            return;
        }
        const auto r = Rectangle<float> ((float) x, (float) y + h * 0.5f - 2.0f, (float) w, 4.0f);
        g.setColour (Theme::border);
        g.fillRoundedRectangle (r, 2.0f);
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const float zeroX = bipolar ? (float) x + (float) s.valueToProportionOfLength (0.0) * w : (float) x;
        g.setColour (Theme::purple);
        g.fillRoundedRectangle (Rectangle<float>::leftTopRightBottom (jmin (zeroX, pos), r.getY(), jmax (zeroX, pos), r.getBottom()), 2.0f);
        g.setColour (Theme::text);
        g.fillEllipse (pos - 5.0f, r.getCentreY() - 5.0f, 10.0f, 10.0f);
    }

    juce::Label* UhudLookAndFeel::createSliderTextBox (juce::Slider& s)
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (Theme::font (12.0f));
        l->setJustificationType (juce::Justification::centred);
        l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
        return l;
    }

    void UhudLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
    {
        using namespace juce;
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        const auto custom = b.findColour (TextButton::buttonOnColourId);
        Colour fill = on ? custom.withAlpha (0.22f) : Theme::panelHi;
        if (over) fill = fill.brighter (0.08f);
        if (down) fill = fill.darker (0.1f);
        // segmented controls: connected edges are square
        const bool cl = b.isConnectedOnLeft(), cr = b.isConnectedOnRight();
        Path shape;
        shape.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 6.0f, 6.0f,
                                   ! cl, ! cr, ! cl, ! cr);
        g.setColour (fill);
        g.fillPath (shape);
        g.setColour (on ? custom : Theme::border);
        g.strokePath (shape, PathStrokeType (on ? 1.4f : 1.0f));
    }

    void UhudLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
    {
        g.setFont (getTextButtonFont (b, b.getHeight()));
        g.setColour (b.getToggleState() ? juce::Colours::white : Theme::text.withAlpha (b.isEnabled() ? 0.9f : 0.4f));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 2), juce::Justification::centred, 1);
    }

    juce::Font UhudLookAndFeel::getTextButtonFont (juce::TextButton&, int h)
    {
        return Theme::font (juce::jmin (14.0f, (float) h * 0.5f));
    }

    void UhudLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
    {
        using namespace juce;
        auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (box.findColour (ComboBox::backgroundColourId));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (box.hasKeyboardFocus (false) ? Theme::purple : box.findColour (ComboBox::outlineColourId));
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        Path arrow;
        const float ax = (float) w - 16.0f, ay = (float) h * 0.5f;
        arrow.startNewSubPath (ax - 4.0f, ay - 2.0f);
        arrow.lineTo (ax, ay + 2.0f);
        arrow.lineTo (ax + 4.0f, ay - 2.0f);
        g.setColour (Theme::textDim);
        g.strokePath (arrow, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    juce::Font UhudLookAndFeel::getComboBoxFont (juce::ComboBox&) { return Theme::font (13.0f); }

    void UhudLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
    {
        label.setBounds (6, 1, box.getWidth() - 26, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }

    void UhudLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
    {
        g.fillAll (Theme::panel);
        g.setColour (Theme::border);
        g.drawRect (0, 0, w, h);
    }

    void UhudLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                                             bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                                             const juce::String& shortcut, const juce::Drawable* icon, const juce::Colour* textColour)
    {
        using namespace juce;
        if (isSeparator)
        {
            g.setColour (Theme::border);
            g.fillRect (area.reduced (6, 0).withHeight (1).withY (area.getCentreY()));
            return;
        }
        auto r = area.reduced (2, 0);
        if (isHighlighted && isActive)
        {
            g.setColour (Theme::purple.withAlpha (0.25f));
            g.fillRoundedRectangle (r.toFloat(), 4.0f);
        }
        if (isTicked)
        {
            g.setColour (Theme::purpleHi);
            g.fillEllipse ((float) r.getX() + 7.0f, (float) r.getCentreY() - 3.0f, 6.0f, 6.0f);
        }
        if (icon != nullptr)
            icon->drawWithin (g, r.removeFromLeft (r.getHeight()).reduced (4).toFloat(), RectanglePlacement::centred, 1.0f);

        g.setColour (textColour != nullptr ? *textColour : (isActive ? Theme::text : Theme::textDim));
        g.setFont (getPopupMenuFont());
        auto textArea = r.withTrimmedLeft (20).withTrimmedRight (hasSubMenu ? 20 : 8);
        g.drawFittedText (text, textArea, Justification::centredLeft, 1);
        if (shortcut.isNotEmpty())
        {
            g.setColour (Theme::textDim);
            g.drawText (shortcut, textArea, Justification::centredRight);
        }
        if (hasSubMenu)
        {
            Path p;
            const float x = (float) r.getRight() - 12.0f, y = (float) r.getCentreY();
            p.startNewSubPath (x, y - 4.0f); p.lineTo (x + 4.0f, y); p.lineTo (x, y + 4.0f);
            g.setColour (Theme::textDim);
            g.strokePath (p, PathStrokeType (1.5f));
        }
    }

    juce::Font UhudLookAndFeel::getPopupMenuFont() { return Theme::font (14.0f); }

    void UhudLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
    {
        g.fillAll (Theme::panelHi);
        g.setColour (Theme::border);
        g.drawRect (0, 0, w, h);
        g.setColour (Theme::text);
        g.setFont (Theme::font (13.0f));
        g.drawFittedText (text, 6, 2, w - 12, h - 4, juce::Justification::centredLeft, 4);
    }

    void UhudLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
    {
        g.fillAll (label.findColour (juce::Label::backgroundColourId));
        if (label.isBeingEdited()) return;
        const float alpha = label.isEnabled() ? 1.0f : 0.45f;
        g.setColour (label.findColour (juce::Label::textColourId).withMultipliedAlpha (alpha));
        g.setFont (getLabelFont (label));
        g.drawFittedText (label.getText(), label.getBorderSize().subtractedFrom (label.getLocalBounds()),
                          label.getJustificationType(), 1, label.getMinimumHorizontalScale());
    }

    juce::Font UhudLookAndFeel::getLabelFont (juce::Label& l)
    {
        return Theme::font (l.getFont().getHeight());
    }

    // ============================================================================================
    IconButton::IconButton (const juce::String& name, Icon i) : juce::Button (name), icon (i) {}

    juce::Path IconButton::makeIcon (Icon icon, juce::Rectangle<float> r)
    {
        using namespace juce;
        Path p;
        const auto c = r.getCentre();
        const float s = jmin (r.getWidth(), r.getHeight()) * 0.5f;
        switch (icon)
        {
            case Icon::Undo:
            case Icon::Redo:
            {
                const float rr = s * 0.62f;
                const float a0 = -2.2f, a1 = 1.6f;
                p.addCentredArc (c.x, c.y, rr, rr, 0.0f, a0, a1, true);
                const Point<float> tip (c.x + rr * std::sin (a0), c.y - rr * std::cos (a0));
                p.startNewSubPath (tip.translated (-s * 0.05f, -s * 0.42f));
                p.lineTo (tip);
                p.lineTo (tip.translated (s * 0.42f, s * 0.02f));
                if (icon == Icon::Redo) p.applyTransform (AffineTransform::scale (-1.0f, 1.0f, c.x, c.y));
                break;
            }
            case Icon::Prev:
                p.startNewSubPath (c.x + s * 0.2f, c.y - s * 0.45f); p.lineTo (c.x - s * 0.25f, c.y); p.lineTo (c.x + s * 0.2f, c.y + s * 0.45f);
                break;
            case Icon::Next:
                p.startNewSubPath (c.x - s * 0.2f, c.y - s * 0.45f); p.lineTo (c.x + s * 0.25f, c.y); p.lineTo (c.x - s * 0.2f, c.y + s * 0.45f);
                break;
            case Icon::Gear:
            {
                const int teeth = 8;
                for (int i = 0; i < teeth; ++i)
                {
                    const float a = MathConstants<float>::twoPi * i / teeth;
                    p.addRectangle (-s * 0.13f, -s * 0.9f, s * 0.26f, s * 0.3f);
                    p.applyTransform (AffineTransform::rotation (MathConstants<float>::twoPi / teeth));
                    ignoreUnused (a);
                }
                p.applyTransform (AffineTransform::translation (c));
                p.addEllipse (c.x - s * 0.6f, c.y - s * 0.6f, s * 1.2f, s * 1.2f);
                p.addEllipse (c.x - s * 0.25f, c.y - s * 0.25f, s * 0.5f, s * 0.5f);
                break;
            }
            case Icon::Fullscreen:
            {
                const float a = s * 0.75f, l = s * 0.4f;
                for (int sx = -1; sx <= 1; sx += 2)
                    for (int sy = -1; sy <= 1; sy += 2)
                    {
                        p.startNewSubPath (c.x + sx * a, c.y + sy * (a - l));
                        p.lineTo (c.x + sx * a, c.y + sy * a);
                        p.lineTo (c.x + sx * (a - l), c.y + sy * a);
                    }
                break;
            }
            case Icon::Close:
                p.startNewSubPath (c.x - s * 0.45f, c.y - s * 0.45f); p.lineTo (c.x + s * 0.45f, c.y + s * 0.45f);
                p.startNewSubPath (c.x + s * 0.45f, c.y - s * 0.45f); p.lineTo (c.x - s * 0.45f, c.y + s * 0.45f);
                break;
            case Icon::Bolt:
                p.startNewSubPath (c.x + s * 0.15f, c.y - s * 0.9f);
                p.lineTo (c.x - s * 0.45f, c.y + s * 0.1f); p.lineTo (c.x - s * 0.02f, c.y + s * 0.1f);
                p.lineTo (c.x - s * 0.15f, c.y + s * 0.9f); p.lineTo (c.x + s * 0.45f, c.y - s * 0.12f);
                p.lineTo (c.x + s * 0.02f, c.y - s * 0.12f); p.closeSubPath();
                break;
            case Icon::Link:
                p.addRoundedRectangle (c.x - s * 0.85f, c.y - s * 0.3f, s * 1.0f, s * 0.6f, s * 0.3f);
                p.addRoundedRectangle (c.x - s * 0.15f, c.y - s * 0.3f, s * 1.0f, s * 0.6f, s * 0.3f);
                break;
            case Icon::Trash:
                p.addRectangle (c.x - s * 0.45f, c.y - s * 0.35f, s * 0.9f, s * 1.1f);
                p.startNewSubPath (c.x - s * 0.65f, c.y - s * 0.55f); p.lineTo (c.x + s * 0.65f, c.y - s * 0.55f);
                break;
            case Icon::Power:
                p.addCentredArc (c.x, c.y + s * 0.05f, s * 0.6f, s * 0.6f, 0.0f, 0.6f, MathConstants<float>::twoPi - 0.6f, true);
                p.startNewSubPath (c.x, c.y - s * 0.8f); p.lineTo (c.x, c.y - s * 0.1f);
                break;
            case Icon::Folder:
                p.startNewSubPath (c.x - s * 0.8f, c.y - s * 0.5f);
                p.lineTo (c.x - s * 0.2f, c.y - s * 0.5f); p.lineTo (c.x, c.y - s * 0.3f);
                p.lineTo (c.x + s * 0.8f, c.y - s * 0.3f); p.lineTo (c.x + s * 0.8f, c.y + s * 0.6f);
                p.lineTo (c.x - s * 0.8f, c.y + s * 0.6f); p.closeSubPath();
                break;
            case Icon::Help:
                break;
        }
        return p;
    }

    void IconButton::paintButton (juce::Graphics& g, bool over, bool down)
    {
        using namespace juce;
        auto r = getLocalBounds().toFloat();
        if (getToggleState())
        {
            g.setColour (Theme::purple.withAlpha (0.2f));
            g.fillRoundedRectangle (r.reduced (1.0f), 6.0f);
        }
        auto col = isEnabled() ? (over ? Colours::white : Theme::text.withAlpha (0.85f)) : Theme::textDim.withAlpha (0.4f);
        if (down) col = Theme::purpleHi;
        g.setColour (col);
        auto ir = r.withSizeKeepingCentre (jmin (r.getWidth(), r.getHeight()), jmin (r.getWidth(), r.getHeight())).reduced (jmin (r.getWidth(), r.getHeight()) * 0.22f);
        auto path = makeIcon (icon, ir);
        if (icon == Icon::Bolt)
            g.fillPath (path);
        else if (icon == Icon::Gear)
        {
            path.setUsingNonZeroWinding (false);
            g.fillPath (path);
        }
        else
            g.strokePath (path, PathStrokeType (1.7f, PathStrokeType::curved, PathStrokeType::rounded));
    }
}
