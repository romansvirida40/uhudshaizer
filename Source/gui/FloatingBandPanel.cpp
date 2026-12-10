#include "FloatingBandPanel.h"

namespace uhud::gui
{
    // ============================================================================================
    // ValueLabel
    ValueLabel::ValueLabel()
    {
        setRepaintsOnMouseActivity (true);
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }

    void ValueLabel::bind (UhudshaizerAudioProcessor& p, int band, Kind k)
    {
        kind = k;
        const char* suffix = k == Kind::Freq ? ID::freq : k == Kind::Gain ? ID::gain : k == Kind::Slope ? ID::slope : ID::q;
        param = p.apvts.getParameter (ID::band (band, suffix));
        shown = text();
        startTimerHz (20);
        repaint();
    }

    void ValueLabel::unbind()
    {
        stopTimer();
        param = nullptr;
        editor.reset();
    }

    juce::String ValueLabel::text() const
    {
        if (param == nullptr) return "-";
        const float v = param->convertFrom0to1 (param->getValue());
        switch (kind)
        {
            case Kind::Freq:  return v >= 1000.0f ? juce::String (v / 1000.0f, 2) + " kHz" : juce::String (v, 2) + " Hz";
            case Kind::Gain:  return (v > 0.004f ? "+" : "") + juce::String (v, 2) + " dB";
            case Kind::Slope: return juce::String (juce::roundToInt (v)) + " dB/oct";
            case Kind::Q:     return "Q: " + juce::String (v, 3);
        }
        return {};
    }

    void ValueLabel::timerCallback()
    {
        const auto t = text();
        if (t != shown) { shown = t; repaint(); }
    }

    void ValueLabel::paint (juce::Graphics& g)
    {
        const bool hot = isMouseOverOrDragging() && isEnabled();
        if (hot)
        {
            g.setColour (accent.withAlpha (0.14f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
        }
        g.setColour (isEnabled() ? (hot ? juce::Colours::white : Theme::text) : Theme::textDim.withAlpha (0.5f));
        g.setFont (Theme::font (14.0f, kind == Kind::Freq));
        g.drawText (shown, getLocalBounds().reduced (4, 0), juce::Justification::centredLeft);
    }

    float ValueLabel::defaultValue() const
    {
        switch (kind)
        {
            case Kind::Gain:  return 0.0f;
            case Kind::Q:     return 1.0f;
            case Kind::Slope: return 24.0f;
            case Kind::Freq:  return 1000.0f;
        }
        return 0.0f;
    }

    void ValueLabel::setNormalised (float v)
    {
        if (param != nullptr) param->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v));
    }

    void ValueLabel::mouseDown (const juce::MouseEvent& e)
    {
        if (param == nullptr || ! isEnabled()) return;
        if (e.mods.isAltDown() || e.mods.isCommandDown())        // Alt/Ctrl+click: back to default
        {
            param->beginChangeGesture();
            setNormalised (param->convertTo0to1 (defaultValue()));
            param->endChangeGesture();
            return;
        }
        dragStart = param->getValue();
        dragging = true;
        param->beginChangeGesture();
    }

    void ValueLabel::mouseDrag (const juce::MouseEvent& e)
    {
        if (! dragging || param == nullptr) return;
        // up / right = more. Shift = fine.
        const float px = (float) (e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY());
        const float perPixel = e.mods.isShiftDown() ? 0.0006f : 0.0035f;
        setNormalised (dragStart + px * perPixel);
    }

    void ValueLabel::mouseUp (const juce::MouseEvent&)
    {
        if (dragging && param != nullptr) param->endChangeGesture();
        dragging = false;
    }

    void ValueLabel::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
    {
        if (param == nullptr || ! isEnabled()) return;
        const float step = (e.mods.isShiftDown() ? 0.002f : 0.012f) * (w.deltaY >= 0.0f ? 1.0f : -1.0f) * (w.isReversed ? -1.0f : 1.0f);
        param->beginChangeGesture();
        setNormalised (param->getValue() + step);
        param->endChangeGesture();
    }

    void ValueLabel::mouseDoubleClick (const juce::MouseEvent&)
    {
        if (param == nullptr || ! isEnabled()) return;
        editor = std::make_unique<juce::TextEditor>();
        addAndMakeVisible (*editor);
        editor->setBounds (getLocalBounds());
        editor->setFont (Theme::font (14.0f));
        editor->setColour (juce::TextEditor::backgroundColourId, Theme::bg0);
        editor->setColour (juce::TextEditor::textColourId, juce::Colours::white);
        editor->setColour (juce::TextEditor::outlineColourId, accent);
        const float v = param->convertFrom0to1 (param->getValue());
        editor->setText (kind == Kind::Freq ? juce::String (v, 2) : kind == Kind::Slope ? juce::String (juce::roundToInt (v)) : juce::String (v, kind == Kind::Q ? 3 : 2), false);
        editor->selectAll();
        editor->grabKeyboardFocus();
        // the editor is closed asynchronously (it can't delete itself inside its own callback)
        const juce::Component::SafePointer<ValueLabel> self (this);
        auto close = [self] { juce::MessageManager::callAsync ([self] { if (self != nullptr) self->editor.reset(); }); };
        auto commit = [this, close]
        {
            if (editor == nullptr || param == nullptr) return;
            auto t = editor->getText().trim().toLowerCase();
            float v = t.getFloatValue();
            if (kind == Kind::Freq && t.containsChar ('k')) v *= 1000.0f;
            if (onUserTyped) onUserTyped();
            param->beginChangeGesture();
            setNormalised (param->convertTo0to1 (v));
            param->endChangeGesture();
            close();
        };
        editor->onReturnKey = commit;
        editor->onFocusLost = commit;
        editor->onEscapeKey = close;
    }

    // ============================================================================================
    juce::Path makeShapeIcon (FilterType type, juce::Rectangle<float> r)
    {
        juce::Path p;
        const float x0 = r.getX(), x1 = r.getRight(), w = r.getWidth();
        const float mid = r.getCentreY(), top = r.getY() + r.getHeight() * 0.18f, bot = r.getBottom() - r.getHeight() * 0.12f;
        auto curve = [&] (std::function<float (float)> f)     // f: 0..1 -> y
        {
            for (int i = 0; i <= 24; ++i)
            {
                const float t = (float) i / 24.0f;
                const float x = x0 + t * w, y = f (t);
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
        };
        auto smoothstep = [] (float a, float b, float t) { t = juce::jlimit (0.0f, 1.0f, (t - a) / (b - a)); return t * t * (3.0f - 2.0f * t); };
        switch (type)
        {
            case FilterType::Bell:      curve ([&] (float t) { const float d = (t - 0.5f) / 0.17f; return mid - (mid - top) * std::exp (-d * d); }); break;
            case FilterType::LowShelf:  curve ([&] (float t) { return top + (mid - top) * smoothstep (0.3f, 0.7f, t); }); break;
            case FilterType::HighShelf: curve ([&] (float t) { return mid - (mid - top) * smoothstep (0.3f, 0.7f, t); }); break;
            case FilterType::HighPass:  curve ([&] (float t) { return bot - (bot - mid) * smoothstep (0.05f, 0.55f, t); }); break;
            case FilterType::LowPass:   curve ([&] (float t) { return mid + (bot - mid) * smoothstep (0.45f, 0.95f, t); }); break;
            case FilterType::Notch:     curve ([&] (float t) { const float d = (t - 0.5f) / 0.07f; return mid + (bot - mid) * std::exp (-d * d); }); break;
            case FilterType::BandPass:  curve ([&] (float t) { const float d = (t - 0.5f) / 0.22f; return bot - (bot - top) * std::exp (-d * d); }); break;
            case FilterType::TiltShelf: curve ([&] (float t) { return bot - (bot - top) * smoothstep (0.15f, 0.85f, t); }); break;
            case FilterType::AllPass:
                p.startNewSubPath (x0, mid); p.lineTo (x1, mid);
                p.startNewSubPath (r.getCentreX() - w * 0.12f, mid + r.getHeight() * 0.25f);
                p.lineTo (r.getCentreX() + w * 0.12f, mid - r.getHeight() * 0.25f);
                break;
        }
        return p;
    }

    namespace
    {
        // row order: the way people reach for them
        const FilterType shapeOrder[] { FilterType::Bell, FilterType::LowShelf, FilterType::HighPass, FilterType::LowPass,
                                        FilterType::HighShelf, FilterType::Notch, FilterType::BandPass, FilterType::TiltShelf,
                                        FilterType::AllPass };
        constexpr int kShapes = (int) (sizeof (shapeOrder) / sizeof (shapeOrder[0]));
        constexpr int kCell = 34;

        juce::Path powerIcon (juce::Rectangle<float> r)
        {
            juce::Path p;
            const auto c = r.getCentre();
            const float rad = r.getWidth() * 0.34f;
            p.addCentredArc (c.x, c.y + 1.0f, rad, rad, 0.0f, 0.75f, juce::MathConstants<float>::twoPi - 0.75f, true);
            p.startNewSubPath (c.x, c.y - rad - 1.5f);
            p.lineTo (c.x, c.y);
            return p;
        }

        juce::Path headphonesIcon (juce::Rectangle<float> r)
        {
            juce::Path p;
            const auto c = r.getCentre();
            const float rad = r.getWidth() * 0.36f;
            p.addCentredArc (c.x, c.y + 1.0f, rad, rad, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
            juce::Path s;
            juce::PathStrokeType (1.6f).createStrokedPath (s, p);
            s.addRoundedRectangle (c.x - rad - 2.0f, c.y + 1.0f, 4.5f, rad * 0.95f, 1.5f);
            s.addRoundedRectangle (c.x + rad - 2.5f, c.y + 1.0f, 4.5f, rad * 0.95f, 1.5f);
            return s;
        }
    }

    // ============================================================================================
    FloatingBandPanel::FloatingBandPanel (UhudshaizerAudioProcessor& p) : processor (p)
    {
        for (auto* l : { &freqLabel, &gainLabel, &qLabel })
        {
            addAndMakeVisible (l);
            l->onUserTyped = [this] { if (onUserTyped) onUserTyped(); };
        }
        freqLabel.setTooltip ("Frequency: drag, wheel or double-click to type (e.g. 2.5k). Shift = fine, Alt+click = default");
        gainLabel.setTooltip ("Gain (for cuts: slope). Drag, wheel or double-click to type. Alt+click = 0 dB");
        qLabel.setTooltip ("Q / bandwidth. Drag, wheel or double-click to type");

        stereoBox.addItemList (stereoModeNames(), 1);
        contentBox.addItemList (contentNames(), 1);
        stereoBox.setTooltip ("Stereo placement");
        contentBox.setTooltip ("Process all of the signal, only its transients (attacks) or only its sustain (body / tails)");
        slope.setSliderStyle (juce::Slider::LinearBar);
        slope.setTextBoxIsEditable (true);
        slope.setDoubleClickReturnValue (true, 24.0);
        slope.setTooltip ("Slope, continuous 6..96 dB/oct");
        scButton.setClickingTogglesState (true);
        scButton.setTooltip ("Dynamics triggered by the external sidechain input");
        scButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffffa040));
        for (auto* c : std::initializer_list<juce::Component*> { &stereoBox, &contentBox, &slope, &scButton })
            addChildComponent (c);
        setSize (idealWidth(), idealHeight());
    }

    FloatingBandPanel::~FloatingBandPanel()
    {
        if (band >= 0)
            for (auto* s : { ID::type, ID::dynOn, ID::bypass, ID::solo })
                processor.apvts.removeParameterListener (ID::band (band, s), this);
    }

    BandParams FloatingBandPanel::current() const
    {
        return band >= 0 ? processor.readBandParams()[(size_t) band] : BandParams();
    }

    int FloatingBandPanel::idealWidth() const noexcept
    {
        int w = kMainWidth;
        if (shapesOpen) w = juce::jmax (w, kShapes * kCell + 12);
        if (moreOpen)   w = juce::jmax (w, 420);
        return w;
    }

    int FloatingBandPanel::idealHeight() const noexcept
    {
        return kMainHeight + (shapesOpen ? kCell + 10 : 0) + (moreOpen ? 40 : 0);
    }

    juce::Rectangle<int> FloatingBandPanel::shapeRow() const
    {
        const int y = growUp ? (moreOpen ? 40 : 0) : kMainHeight + 4;
        return shapesOpen ? juce::Rectangle<int> (0, y, kShapes * kCell + 12, kCell + 6) : juce::Rectangle<int>();
    }

    juce::Rectangle<int> FloatingBandPanel::shapeCell (int i) const
    {
        return { 6 + i * kCell, shapeRow().getY() + 3, kCell, kCell };
    }

    juce::Rectangle<int> FloatingBandPanel::moreRow() const
    {
        const int y = growUp ? 0 : kMainHeight + (shapesOpen ? kCell + 10 : 0) + 4;
        return moreOpen ? juce::Rectangle<int> (0, y, 420, 36) : juce::Rectangle<int>();
    }

    void FloatingBandPanel::showShapes (bool show)
    {
        const int bottom = getBottom();
        shapesOpen = show;
        if (growUp) setBounds (getX(), bottom - idealHeight(), idealWidth(), idealHeight());
        else        setSize (idealWidth(), idealHeight());
        resized();
        repaint();
    }

    void FloatingBandPanel::showMore (bool show)
    {
        moreOpen = show;
        for (auto* c : std::initializer_list<juce::Component*> { &stereoBox, &contentBox, &slope, &scButton })
            c->setVisible (show);
        const int bottom = getBottom();
        if (growUp) setBounds (getX(), bottom - idealHeight(), idealWidth(), idealHeight());
        else        setSize (idealWidth(), idealHeight());
        resized();
        updateEnablement();
    }

    void FloatingBandPanel::setBand (int newBand)
    {
        if (newBand == band) return;
        if (band >= 0)
            for (auto* s : { ID::type, ID::dynOn, ID::bypass, ID::solo })
                processor.apvts.removeParameterListener (ID::band (band, s), this);

        stereoAtt.reset(); contentAtt.reset(); slopeAtt.reset(); scAtt.reset();
        for (auto* l : { &freqLabel, &gainLabel, &qLabel }) l->unbind();
        band = newBand;
        if (band < 0) return;

        auto& s = processor.apvts;
        stereoAtt  = std::make_unique<ComboAtt> (s, ID::band (band, ID::stereo), stereoBox);
        contentAtt = std::make_unique<ComboAtt> (s, ID::band (band, ID::content), contentBox);
        slopeAtt   = std::make_unique<SliderAtt> (s, ID::band (band, ID::slope), slope);
        scAtt      = std::make_unique<ButtonAtt> (s, ID::band (band, ID::sidechain), scButton);
        for (auto* id : { ID::type, ID::dynOn, ID::bypass, ID::solo })
            s.addParameterListener (ID::band (band, id), this);

        const auto col = Theme::bandColour (band);
        for (auto* l : { &freqLabel, &gainLabel, &qLabel }) l->accent = col;
        freqLabel.bind (processor, band, ValueLabel::Kind::Freq);
        qLabel.bind (processor, band, ValueLabel::Kind::Q);
        updateEnablement();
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
        const auto p = current();
        // middle line: gain for shaping filters, slope for cuts / notch / band pass
        const auto want = p.typeHasGain() ? ValueLabel::Kind::Gain : ValueLabel::Kind::Slope;
        gainLabel.bind (processor, band, want);
        gainLabel.setEnabled (p.typeHasGain() || p.typeHasSlope());
        slope.setEnabled (p.typeHasSlope());
        scButton.setEnabled (p.typeHasGain() && p.dynamic);
        repaint();
    }

    void FloatingBandPanel::setType (FilterType t)
    {
        if (band < 0) return;
        if (auto* prm = processor.apvts.getParameter (ID::band (band, ID::type)))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) (int) t));
            prm->endChangeGesture();
        }
    }

    void FloatingBandPanel::mouseDown (const juce::MouseEvent& e)
    {
        if (band < 0) return;
        const auto pos = e.getPosition();
        auto toggle = [this] (const char* suffix)
        {
            if (auto* prm = processor.apvts.getParameter (ID::band (band, suffix)))
            {
                prm->beginChangeGesture();
                prm->setValueNotifyingHost (prm->getValue() > 0.5f ? 0.0f : 1.0f);
                prm->endChangeGesture();
            }
        };
        if (powerRect().contains (pos))      toggle (ID::bypass);
        else if (soloRect().contains (pos))  toggle (ID::solo);
        else if (dynRect().contains (pos) && current().typeHasGain()) toggle (ID::dynOn);
        else if (closeRect().contains (pos)) { if (onDelete) onDelete(); }
        else if (shapeRect().contains (pos)) showShapes (! shapesOpen);
        else if (moreRect().contains (pos))  showMore (! moreOpen);
        else if (shapesOpen)
            for (int i = 0; i < kShapes; ++i)
                if (shapeCell (i).contains (pos))
                {
                    setType (shapeOrder[i]);
                    showShapes (false);
                    break;
                }
        repaint();
    }

    void FloatingBandPanel::mouseMove (const juce::MouseEvent& e)
    {
        const auto pos = e.getPosition();
        int h = -1;
        if (shapesOpen)
            for (int i = 0; i < kShapes; ++i)
                if (shapeCell (i).contains (pos)) h = i;
        juce::String item;
        struct Hit { juce::Rectangle<int> r; const char* name; };
        const Hit hits[] { { powerRect(), "power" }, { soloRect(), "solo" }, { closeRect(), "close" },
                           { shapeRect(), "shape" }, { dynRect(), "dyn" }, { moreRect(), "more" } };
        for (const auto& hit : hits)
            if (hit.r.contains (pos)) item = hit.name;
        if (h != hoverShape || item != hoverItem)
        {
            hoverShape = h;
            hoverItem = item;
            setTooltip (h >= 0 ? filterTypeNames()[(int) shapeOrder[h]]
                        : item == "power" ? "Band on / off" : item == "solo" ? "Solo: hear only this band"
                        : item == "close" ? "Delete band" : item == "shape" ? "Filter shape" : item == "dyn" ? "Dynamic EQ"
                        : item == "more" ? "More: stereo, transient/sustain, slope, sidechain" : "");
            setMouseCursor (h >= 0 || item.isNotEmpty() ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void FloatingBandPanel::mouseExit (const juce::MouseEvent&)
    {
        hoverShape = -1;
        hoverItem.clear();
        repaint();
    }

    void FloatingBandPanel::paint (juce::Graphics& g)
    {
        using namespace juce;
        const auto p = current();
        const auto col = band >= 0 ? Theme::bandColour (band) : Theme::purple;

        auto box = [&] (Rectangle<int> r)
        {
            if (r.isEmpty()) return;
            const auto f = r.toFloat().reduced (0.5f);
            g.setColour (Theme::bg0.withAlpha (0.95f));
            g.fillRoundedRectangle (f, 8.0f);
            g.setColour (col.withAlpha (0.55f));
            g.drawRoundedRectangle (f, 8.0f, 1.0f);
        };
        box (mainBox());
        box (shapeRow());
        box (moreRow());

        auto button = [&] (Rectangle<int> r, bool on, const char* name, Colour onColour)
        {
            const bool hot = hoverItem == name;
            g.setColour (on ? onColour.withAlpha (0.22f) : Colours::white.withAlpha (hot ? 0.08f : 0.0f));
            g.fillRoundedRectangle (r.toFloat(), 5.0f);
            return on ? onColour : (hot ? Theme::text : Theme::textDim);
        };

        // power (band on) + shape
        {
            const auto c = button (powerRect(), ! p.bypass, "power", Colour (0xffffc23d));
            g.setColour (c);
            g.strokePath (powerIcon (powerRect().toFloat().reduced (4.0f)), PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
            const auto c2 = button (shapeRect(), shapesOpen, "shape", col);
            g.setColour (shapesOpen ? col : c2 == Theme::textDim ? col.withAlpha (0.85f) : col);
            g.strokePath (makeShapeIcon (p.type, shapeRect().toFloat().reduced (4.0f, 6.0f)), PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        // solo, close, dyn, more
        {
            g.setColour (button (soloRect(), p.solo, "solo", Colour (0xffffb21f)));
            g.fillPath (headphonesIcon (soloRect().toFloat().reduced (4.0f)));
            const auto cc = button (closeRect(), false, "close", Theme::red);
            g.setColour (hoverItem == "close" ? Theme::redHi : cc);
            g.strokePath (IconButton::makeIcon (IconButton::Icon::Close, closeRect().toFloat().reduced (5.0f)), PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
            const bool dynOk = p.typeHasGain();
            const auto dc = button (dynRect(), p.dynamic && dynOk, "dyn", Colour (0xffff7a3d));
            g.setColour (dynOk ? dc : Theme::textDim.withAlpha (0.3f));
            g.setFont (Theme::font (11.0f, true));
            g.drawText ("DYN", dynRect(), Justification::centred);
            g.setColour (button (moreRect(), moreOpen, "more", col));
            Path chev;
            const auto m = moreRect().toFloat().getCentre();
            if (moreOpen) { chev.startNewSubPath (m.x - 5.0f, m.y + 2.5f); chev.lineTo (m.x, m.y - 2.5f); chev.lineTo (m.x + 5.0f, m.y + 2.5f); }
            else          { chev.startNewSubPath (m.x - 5.0f, m.y - 2.5f); chev.lineTo (m.x, m.y + 2.5f); chev.lineTo (m.x + 5.0f, m.y - 2.5f); }
            g.strokePath (chev, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
        }

        if (groupSize > 1)
        {
            g.setColour (Theme::purpleHi);
            g.setFont (Theme::font (10.0f));
            g.drawText ("x" + String (groupSize), Rectangle<int> (kMainWidth - 64, mainY() + 26, 30, 14), Justification::centred);
        }

        // shapes
        if (shapesOpen)
            for (int i = 0; i < kShapes; ++i)
            {
                const auto r = shapeCell (i).reduced (2);
                const bool sel = shapeOrder[i] == p.type, hot = i == hoverShape;
                if (sel || hot)
                {
                    g.setColour (sel ? col.withAlpha (0.25f) : Colours::white.withAlpha (0.08f));
                    g.fillRoundedRectangle (r.toFloat(), 5.0f);
                }
                g.setColour (sel ? col : hot ? Theme::text : Theme::textDim);
                g.strokePath (makeShapeIcon (shapeOrder[i], r.toFloat().reduced (5.0f, 8.0f)),
                              PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
            }
    }

    void FloatingBandPanel::resized()
    {
        const int y0 = mainY();
        freqLabel.setBounds (42, y0 + 4, kMainWidth - 42 - 68, 22);
        gainLabel.setBounds (42, y0 + 26, kMainWidth - 42 - 68, 22);
        qLabel.setBounds (42, y0 + 48, kMainWidth - 42 - 68, 20);
        if (moreOpen)
        {
            auto r = moreRow().reduced (8, 6);
            stereoBox.setBounds (r.removeFromLeft (84));
            r.removeFromLeft (6);
            contentBox.setBounds (r.removeFromLeft (100));
            r.removeFromLeft (6);
            scButton.setBounds (r.removeFromRight (40));
            r.removeFromRight (6);
            slope.setBounds (r);
        }
    }
}
