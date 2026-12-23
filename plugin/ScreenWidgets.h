#pragma once
// The controls the editor's pages are made of. Used only by the editor's .cpp files.
// Every change a control makes goes through the processor, so that Undo can take it back.
//
// HOW TO CHANGE: colours are in `palette` below; positions are in uilogic/Layout.cpp;
// gesture speeds are in uilogic/include/ui/Gestures.h.
#include "PluginProcessor.h"

#include "ui/Gestures.h"
#include "ui/Layout.h"
#include "ui/Live.h"
#include "ui/Previews.h"
#include "ui/Randomizer.h"
#include "ui/ValueText.h"

#include <cmath>
#include <memory>
#include <vector>

namespace screen
{
    namespace palette
    {
        const juce::Colour background { 0xff1b212a }, panel { 0xff252e3a }, panelEdge { 0xff364353 },
            well { 0xff161b23 }, control { 0xff323d4c }, accent { 0xff3ec9b6 }, accentDim { 0xff1f5f58 },
            text { 0xffe8eef4 }, quiet { 0xff9aa8b8 }, faint { 0xff66758a }, warning { 0xfff2c14e };
    }

    inline juce::Font font (float height, bool bold = false)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
    }

    inline juce::Rectangle<int> toJuce (const ui::Rect& r) { return { r.x, r.y, r.w, r.h }; }

    inline void drawText (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> area, juce::Colour colour,
                   float height, juce::Justification where = juce::Justification::centred, bool bold = false)
    {
        g.setColour (colour);
        g.setFont (font (height, bold));
        g.drawFittedText (s, area, where, juce::jmax (1, static_cast<int> (area.getHeight() / (height + 1.0f))), 0.85f);
    }

    // ------------------------------------------------------------ Controls

    class ParameterControl : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        ParameterControl (const ui::Item& i, SynthProcessor& s)
            : item (i), synth (s), index (i.parameter), parameter (&s.parameter (i.parameter))
        {
            setTitle (juce::String (parameter->details().name));   // read by screen readers
            setComponentID (juce::String (i.key));
            setWantsKeyboardFocus (true);
            setRepaintsOnMouseActivity (true);
        }

        const ui::Item item;
        SynthProcessor& synth;
        int index;                          // the parameter driven now: item.parameter, or its copy on another layer
        SynthParameter* parameter;
        std::function<void (ParameterControl&)> onTypeRequest;
        // A reason the values alone cannot show, such as a pad control no route uses.
        juce::String outsideReason;

        // Moves the control to another parameter of the same kind, for another layer.
        // Never called during a drag: one needs the mouse on the layer buttons.
        void bind (int next)
        {
            if (next == index || next < 0 || next >= synth::params::count)
                return;
            index = next;
            parameter = &synth.parameter (next);
            setTitle (juce::String (parameter->details().name));
            everShown = false;
            live = -1.0f;
            repaint();
        }

        // Phase 4: where the engine has this control now, 0 to 1 of its travel, or -1.
        void setLive (float position)
        {
            if (position >= 0.0f && std::abs (position - parameter->getValue()) <= ui::markThreshold)
                position = -1.0f;
            if ((position < 0.0f) != (live < 0.0f) || std::abs (position - live) > 0.002f)
            {
                live = position;
                repaint();
            }
        }
        float livePosition() const noexcept             { return live; }

        // Where the value is written, which is also where a typed value goes.
        virtual juce::Rectangle<int> valueArea() const  { return getLocalBounds().removeFromBottom (15); }

        void refresh (const synth::ParameterValues& values)
        {
            auto reason = juce::String (ui::inactiveReason (index, values));
            if (reason.isEmpty())
                reason = outsideReason;
            const float now = parameter->plainValue();
            if (now == shown && reason == inactive && everShown)
                return;
            shown = now;
            inactive = reason;
            everShown = true;
            setDescription (reason);
            setTooltip (reason.isNotEmpty() ? reason : juce::String (item.note));
            repaint();
        }

        juce::String valueText() const
        {
            return juce::String (ui::formatValue (parameter->details(), parameter->plainValue()));
        }

        juce::String helpText() const
        {
            juce::String s = juce::String (parameter->details().name) + ": " + valueText();
            if (inactive.isNotEmpty())
                s << "   " << inactive;
            return s;
        }

        // One whole change: the host sees one automation gesture, and Undo one step.
        // `mergeable` is for wheel notches and arrow keys, which join when close in time.
        void setAsGesture (double position, bool mergeable = false)
        {
            synth.editParameter (index, static_cast<float> (ui::clampPosition (position)), mergeable,
                                 juce::Time::getMillisecondCounterHiRes() / 1000.0);
            repaint();
        }

        void setValueAsGesture (float plainValue)
        {
            setAsGesture (synth::params::toNormalised (parameter->details(), plainValue));
        }

        void stepOnce (int direction, bool fine)
        {
            setAsGesture (ui::stepBy (parameter->details(), parameter->getValue(), direction, fine), true);
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            const int code = key.getKeyCode();
            const bool fine = key.getModifiers().isShiftDown();
            if (code == juce::KeyPress::upKey || code == juce::KeyPress::rightKey)  { stepOnce (1, fine);  return true; }
            if (code == juce::KeyPress::downKey || code == juce::KeyPress::leftKey) { stepOnce (-1, fine); return true; }
            if (code == juce::KeyPress::homeKey)  { setAsGesture (parameter->getDefaultValue()); return true; }
            return false;
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
        {
            // Some systems turn Shift + wheel into sideways travel.
            double delta = std::abs (wheel.deltaY) >= std::abs (wheel.deltaX) ? wheel.deltaY : wheel.deltaX;
            if (wheel.isReversed)
                delta = -delta;
            const int steps = wheelSteps.add (delta, wheel.isSmooth);
            if (steps == 0)
                return;
            double position = parameter->getValue();
            for (int i = 0; i < std::abs (steps); ++i)
                position = ui::stepBy (parameter->details(), position, steps > 0 ? 1 : -1, e.mods.isShiftDown());
            setAsGesture (position, true);
        }

        void focusGained (FocusChangeType) override   { repaint(); }
        void focusLost (FocusChangeType) override     { repaint(); }

        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            struct Value final : juce::AccessibilityValueInterface
            {
                explicit Value (ParameterControl& o) : owner (o) {}
                bool isReadOnly() const override                       { return false; }
                double getCurrentValue() const override                { return owner.parameter->getValue(); }
                juce::String getCurrentValueAsString() const override  { return owner.valueText(); }
                void setValue (double position) override               { owner.setAsGesture (position); }
                void setValueAsString (const juce::String& typed) override
                {
                    float value = 0.0f;
                    if (ui::parseValue (owner.parameter->details(), typed.toStdString(), owner.parameter->plainValue(), value))
                        owner.setValueAsGesture (value);
                }
                AccessibleValueRange getRange() const override         { return { { 0.0, 1.0 }, 0.01 }; }
                ParameterControl& owner;
            };
            return std::make_unique<juce::AccessibilityHandler> (
                *this, juce::AccessibilityRole::slider, juce::AccessibilityActions {},
                juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
        }

    protected:
        float alphaForState() const noexcept          { return inactive.isEmpty() ? 1.0f : 0.38f; }

        void paintFocus (juce::Graphics& g)
        {
            if (hasKeyboardFocus (false))
            {
                g.setColour (palette::accent);
                g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.75f), 4.0f, 1.5f);
            }
        }

    private:
        juce::String inactive;
        float live = -1.0f;
        float shown = 0.0f;
        bool everShown = false;
        ui::WheelSteps wheelSteps;
    };

    // Drag up or down, click the value to type, double-click elsewhere for the default.
    // One drag is one host gesture and one undo step.
    class DragControl : public ParameterControl
    {
    public:
        using ParameterControl::ParameterControl;

        void mouseDown (const juce::MouseEvent& e) override
        {
            dragging = false;
            startedOnValue = valueArea().contains (e.getPosition());
            lastDrag = e.getScreenPosition();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! dragging)
            {
                if (e.getDistanceFromDragStart() < 2)
                    return;
                dragging = true;
                dragPosition = parameter->getValue();
                synth.beginEdit (index);
            }
            const auto now = e.getScreenPosition();
            dragPosition = ui::dragBy (dragPosition, travelDown (lastDrag, now), e.mods.isShiftDown());
            lastDrag = now;
            synth.continueEdit (index, static_cast<float> (dragPosition));
            repaint();
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (dragging)
                synth.endEdit (index);
            else if (startedOnValue && e.getNumberOfClicks() == 1 && onTypeRequest != nullptr)
                onTypeRequest (*this);
            dragging = false;
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (! valueArea().contains (e.getPosition()))
                setAsGesture (parameter->getDefaultValue());
        }

        ~DragControl() override
        {
            if (dragging)
                synth.endEdit (index);
        }

    protected:
        // A drag from one screen point to the next, as pixels moved down (up is negative).
        virtual double travelDown (juce::Point<int> from, juce::Point<int> to) const { return to.y - from.y; }

    private:
        bool dragging = false, startedOnValue = false;
        double dragPosition = 0.0;
        juce::Point<int> lastDrag;
    };

    // A level bar, dragged sideways: the bar's own width covers the whole range. A bar
    // for a range with zero in the middle fills out from the middle.
    class Bar final : public DragControl
    {
    public:
        using DragControl::DragControl;

        juce::Rectangle<int> barArea() const             { return getLocalBounds().withTrimmedTop (15); }
        // The value sits at the right of the name's line, clear of the bar's own marks.
        juce::Rectangle<int> valueArea() const override  { return getLocalBounds().removeFromTop (14).removeFromRight (90); }

        void paint (juce::Graphics& g) override
        {
            const float alpha = alphaForState();
            drawText (g, juce::String (item.label), getLocalBounds().removeFromTop (14),
                      palette::quiet.withMultipliedAlpha (alpha), 12.0f, juce::Justification::centredLeft);
            const auto box = barArea().toFloat().reduced (1.0f);
            g.setColour (isMouseOver() ? palette::background : palette::well);
            g.fillRoundedRectangle (box, 5.0f);
            const auto& info = parameter->details();
            const bool bipolar = info.minimum < 0.0f && info.maximum > 0.0f;
            const auto xOf = [&] (float position) { return box.getX() + position * box.getWidth(); };
            const float origin = xOf (bipolar ? synth::params::toNormalised (info, 0.0f) : 0.0f);
            const float at = xOf (parameter->getValue());
            const auto filled = juce::Rectangle<float>::leftTopRightBottom (juce::jmin (origin, at), box.getY(),
                                                                            juce::jmax (origin, at), box.getBottom());
            if (filled.getWidth() > 0.5f)
            {
                g.setColour (palette::accentDim.withMultipliedAlpha (alpha));
                g.fillRect (filled.reduced (0.0f, 2.0f));
            }
            g.setColour (palette::accent.withMultipliedAlpha (alpha));
            g.fillRect (juce::Rectangle<float> (3.0f, box.getHeight() - 4.0f).withCentre ({ juce::jlimit (box.getX() + 2.5f,
                        box.getRight() - 2.5f, at), box.getCentreY() }));
            g.setColour (palette::panelEdge);
            g.drawRoundedRectangle (box, 5.0f, 1.0f);
            if (bipolar)
            {
                g.setColour (palette::faint.withMultipliedAlpha (alpha));
                g.drawVerticalLine (juce::roundToInt (origin), box.getY() + 3.0f, box.getBottom() - 3.0f);
                drawText (g, "LO", barArea().withWidth (34), palette::quiet.withMultipliedAlpha (alpha), 11.0f);
                drawText (g, "HI", barArea().withTrimmedLeft (barArea().getWidth() - 34),
                          palette::quiet.withMultipliedAlpha (alpha), 11.0f);
            }
            drawText (g, valueText(), valueArea(), palette::text.withMultipliedAlpha (alpha), 12.5f,
                      juce::Justification::centredRight, true);
            paintFocus (g);
        }

    protected:
        double travelDown (juce::Point<int> from, juce::Point<int> to) const override
        {
            const int width = juce::jmax (1, localAreaToGlobal (barArea()).getWidth());
            return -(to.x - from.x) * ui::dragPixelsFullRange / width;
        }
    };

    class Knob final : public DragControl
    {
    public:
        using DragControl::DragControl;

        juce::Rectangle<int> labelArea() const  { return getLocalBounds().removeFromTop (14); }

        void paint (juce::Graphics& g) override
        {
            const float alpha = alphaForState();
            drawText (g, juce::String (item.label), labelArea(), palette::quiet.withMultipliedAlpha (alpha), 12.0f);

            auto middle = getLocalBounds().withTrimmedTop (14).withTrimmedBottom (15).toFloat().reduced (1.0f);
            const float size = juce::jmin (middle.getWidth(), middle.getHeight());
            const auto dial = middle.withSizeKeepingCentre (size, size).reduced (3.0f);
            const float radius = dial.getWidth() * 0.5f;
            const auto centre = dial.getCentre();
            constexpr float first = -2.356f, last = 2.356f;             // 270 degrees
            const float position = parameter->getValue();
            const float angle = first + position * (last - first);
            const auto& info = parameter->details();
            const float origin = info.minimum < 0.0f && info.maximum > 0.0f && info.unit != synth::params::Unit::decibels
                                     ? first + synth::params::toNormalised (info, 0.0f) * (last - first) : first;

            g.setColour (palette::control.withMultipliedAlpha (alpha));
            g.fillEllipse (dial.reduced (4.5f));
            const juce::PathStrokeType stroke (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
            juce::Path track, filled;
            track.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, first, last, true);
            g.setColour (palette::well);
            g.strokePath (track, stroke);
            if (std::abs (angle - origin) > 0.01f)
            {
                filled.addCentredArc (centre.x, centre.y, radius, radius, 0.0f,
                                      juce::jmin (origin, angle), juce::jmax (origin, angle), true);
                g.setColour (palette::accent.withMultipliedAlpha (alpha));
                g.strokePath (filled, stroke);
            }
            g.setColour (palette::text.withMultipliedAlpha (alpha));
            g.drawLine ({ centre.getPointOnCircumference (radius * 0.28f, angle),
                          centre.getPointOnCircumference (radius * 0.72f, angle) }, 2.2f);
            if (livePosition() >= 0.0f)
            {
                // The engine's value now, moved by routes, envelopes or the keyboard.
                const auto at = centre.getPointOnCircumference (radius, first + livePosition() * (last - first));
                g.setColour (palette::warning);
                g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (at));
            }

            if (isMouseOver())
            {
                g.setColour (palette::well);
                g.fillRoundedRectangle (valueArea().toFloat(), 3.0f);
            }
            drawText (g, valueText(), valueArea(), palette::text.withMultipliedAlpha (alpha), 12.0f);
            paintFocus (g);
        }
    };

    // A row of choices, or a single on/off button.
    class Segments final : public ParameterControl
    {
    public:
        using ParameterControl::ParameterControl;

        void paint (juce::Graphics& g) override
        {
            const float alpha = alphaForState();
            const int selected = static_cast<int> (std::lround (parameter->plainValue()));
            auto area = getLocalBounds().toFloat().reduced (1.0f);
            if (item.widget == ui::Widget::toggle)
            {
                const bool on = selected == 1;
                g.setColour ((on ? palette::accent : palette::control).withMultipliedAlpha (alpha));
                g.fillRoundedRectangle (area, 5.0f);
                drawText (g, juce::String (item.label) + (on ? " on" : " off"), getLocalBounds(),
                          (on ? palette::well : palette::text).withMultipliedAlpha (alpha), 12.5f,
                          juce::Justification::centred, on);
            }
            else
            {
                g.setColour (palette::well);
                g.fillRoundedRectangle (area, 5.0f);
                const int count = static_cast<int> (item.segments.size());
                for (int i = 0; i < count; ++i)
                {
                    const auto cell = segmentArea (i, count);
                    const bool on = i == selected;
                    if (on || (isMouseOver() && cell.contains (getMouseXYRelative())))
                    {
                        g.setColour ((on ? palette::accent : palette::control).withMultipliedAlpha (alpha));
                        g.fillRoundedRectangle (cell.toFloat().reduced (2.0f), 4.0f);
                    }
                    drawText (g, juce::String (item.segments[static_cast<std::size_t> (i)]), cell,
                              (on ? palette::well : palette::text).withMultipliedAlpha (alpha), 12.0f,
                              juce::Justification::centred, on);
                }
            }
            paintFocus (g);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! getLocalBounds().contains (e.getPosition()) || e.mods.isPopupMenu())
                return;
            const auto& info = parameter->details();
            if (item.widget == ui::Widget::toggle)
            {
                setValueAsGesture (parameter->plainValue() >= 0.5f ? 0.0f : 1.0f);
                return;
            }
            const int count = static_cast<int> (item.segments.size());
            for (int i = 0; i < count; ++i)
                if (segmentArea (i, count).contains (e.getPosition()) && static_cast<float> (i) != parameter->plainValue())
                    setValueAsGesture (synth::params::limit (info, static_cast<float> (i)));
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (item.widget == ui::Widget::toggle
                && (key.getKeyCode() == juce::KeyPress::returnKey || key.getKeyCode() == juce::KeyPress::spaceKey))
            {
                setValueAsGesture (parameter->plainValue() >= 0.5f ? 0.0f : 1.0f);
                return true;
            }
            return ParameterControl::keyPressed (key);
        }

    private:
        juce::Rectangle<int> segmentArea (int i, int count) const
        {
            const int from = getWidth() * i / count, to = getWidth() * (i + 1) / count;
            return { from, 0, to - from, getHeight() };
        }
    };

    // Phase 25: how much to randomize, 0.1% to 50%, with more room for small amounts.
    // Not a parameter: it changes no sound and makes no undo step. Drag sideways (Shift:
    // fine), double-click for 10%, click the number to type it.
    class AmountSlider final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        AmountSlider (const ui::Item& i, SynthProcessor& p) : item (i), synth (p)
        {
            setTitle ("Randomize amount");
            setTooltip (juce::String (i.note));
            setComponentID (juce::String (i.key));
            setWantsKeyboardFocus (true);
            setRepaintsOnMouseActivity (true);
            box.setFont (font (12.5f));
            box.setJustification (juce::Justification::centred);
            box.setTitle ("Type a randomize amount");
            box.onReturnKey = [this] { finishTyping (true); };
            box.onEscapeKey = [this] { finishTyping (false); };
            box.onFocusLost = [this] { finishTyping (false); };
            addChildComponent (box);
        }
        ~AmountSlider() override                    { box.onFocusLost = nullptr; }

        const ui::Item item;

        juce::Rectangle<int> nameArea() const       { return getLocalBounds().removeFromLeft (62); }
        juce::Rectangle<int> valueArea() const      { return getLocalBounds().removeFromRight (64); }
        juce::Rectangle<int> barArea() const        { return getLocalBounds().withTrimmedLeft (62).withTrimmedRight (68); }
        juce::String valueText() const              { return juce::String (ui::formatRandomAmount (synth.randomizeAmount())); }
        juce::TextEditor& typingBox() noexcept      { return box; }

        void refresh()
        {
            const double now = synth.randomizeAmount();
            if (now != shown)
            {
                shown = now;
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            drawText (g, juce::String (item.label), nameArea(), palette::quiet, 12.5f, juce::Justification::centredLeft);
            const auto bar = barArea().toFloat().reduced (1.0f);
            g.setColour (isMouseOver() ? palette::background : palette::well);
            g.fillRoundedRectangle (bar, 5.0f);
            const float at = bar.getX() + static_cast<float> (ui::randomPositionOf (synth.randomizeAmount())) * bar.getWidth();
            g.setColour (palette::accentDim);
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (bar.getX(), bar.getY() + 2.0f, at, bar.getBottom() - 2.0f));
            g.setColour (palette::accent);
            g.fillRect (juce::Rectangle<float> (3.0f, bar.getHeight() - 4.0f)
                            .withCentre ({ juce::jlimit (bar.getX() + 2.5f, bar.getRight() - 2.5f, at), bar.getCentreY() }));
            g.setColour (palette::panelEdge);
            g.drawRoundedRectangle (bar, 5.0f, 1.0f);
            // The scale is not even, so it is marked.
            for (const auto& [amount, name] : { std::pair<double, const char*> { 0.01, "1%" }, { 0.1, "10%" } })
            {
                const float x = bar.getX() + static_cast<float> (ui::randomPositionOf (amount)) * bar.getWidth();
                g.setColour (palette::quiet.withAlpha (0.6f));
                g.drawVerticalLine (juce::roundToInt (x), bar.getY() + 3.0f, bar.getBottom() - 3.0f);
                drawText (g, name, { juce::roundToInt (x) + 3, barArea().getY(), 30, barArea().getHeight() }, palette::quiet,
                          10.5f, juce::Justification::centredLeft);
            }
            drawText (g, valueText(), valueArea(), palette::text, 13.0f, juce::Justification::centredRight, true);
            if (hasKeyboardFocus (false))
            {
                g.setColour (palette::accent);
                g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.75f), 4.0f, 1.5f);
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            dragging = false;
            startedOnValue = valueArea().contains (e.getPosition());
            lastX = e.getScreenPosition().x;
            position = ui::randomPositionOf (synth.randomizeAmount());
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! dragging && e.getDistanceFromDragStart() < 2)
                return;
            dragging = true;
            const int x = e.getScreenPosition().x;
            const int width = juce::jmax (1, localAreaToGlobal (barArea()).getWidth());
            position = ui::clampPosition (position + (x - lastX) / static_cast<double> (width)
                                                         * (e.mods.isShiftDown() ? ui::fineFactor : 1.0));
            lastX = x;
            set (ui::randomAmountAt (position));
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! dragging && startedOnValue && e.getNumberOfClicks() == 1)
                openTyping();
            dragging = false;
        }
        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (! valueArea().contains (e.getPosition()))
                set (ui::defaultRandomAmount);
        }
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
        {
            double delta = std::abs (wheel.deltaY) >= std::abs (wheel.deltaX) ? wheel.deltaY : wheel.deltaX;
            if (wheel.isReversed)
                delta = -delta;
            const int steps = wheelSteps.add (delta, wheel.isSmooth);
            if (steps != 0)
                step (steps, e.mods.isShiftDown());
        }
        bool keyPressed (const juce::KeyPress& key) override
        {
            const int code = key.getKeyCode();
            const bool fine = key.getModifiers().isShiftDown();
            if (code == juce::KeyPress::upKey || code == juce::KeyPress::rightKey)  { step (1, fine);  return true; }
            if (code == juce::KeyPress::downKey || code == juce::KeyPress::leftKey) { step (-1, fine); return true; }
            if (code == juce::KeyPress::homeKey)   { set (ui::defaultRandomAmount); return true; }
            if (code == juce::KeyPress::returnKey) { openTyping(); return true; }
            return false;
        }
        void focusGained (FocusChangeType) override   { repaint(); }
        void focusLost (FocusChangeType) override     { repaint(); }

        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            struct Value final : juce::AccessibilityValueInterface
            {
                explicit Value (AmountSlider& o) : owner (o) {}
                bool isReadOnly() const override                       { return false; }
                double getCurrentValue() const override                { return ui::randomPositionOf (owner.synth.randomizeAmount()); }
                juce::String getCurrentValueAsString() const override  { return owner.valueText(); }
                void setValue (double p) override                      { owner.set (ui::randomAmountAt (p)); }
                void setValueAsString (const juce::String& typed) override
                {
                    double amount = 0.0;
                    if (ui::parseRandomAmount (typed.toStdString(), amount))
                        owner.set (amount);
                }
                AccessibleValueRange getRange() const override         { return { { 0.0, 1.0 }, 0.01 }; }
                AmountSlider& owner;
            };
            return std::make_unique<juce::AccessibilityHandler> (
                *this, juce::AccessibilityRole::slider, juce::AccessibilityActions {},
                juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
        }

    private:
        void set (double amount)                      { synth.setRandomizeAmount (amount); refresh(); }
        void step (int direction, bool fine)
        {
            set (ui::randomAmountAt (ui::randomPositionOf (synth.randomizeAmount())
                                     + direction * ui::wheelStepSize * (fine ? ui::fineFactor : 1.0)));
        }
        void openTyping()
        {
            box.setBounds (valueArea());
            box.setText (valueText(), false);
            box.setVisible (true);
            box.grabKeyboardFocus();
            box.selectAll();
        }
        void finishTyping (bool apply)
        {
            if (! box.isVisible())
                return;
            double amount = 0.0;
            if (apply && ui::parseRandomAmount (box.getText().toStdString(), amount))
                set (amount);
            box.setVisible (false);
        }

        SynthProcessor& synth;
        juce::TextEditor box;
        ui::WheelSteps wheelSteps;
        double position = 0.0, shown = -1.0;
        int lastX = 0;
        bool dragging = false, startedOnValue = false;
    };

    class Preview final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit Preview (const ui::Item& i) : item (i)
        {
            setTooltip (juce::String (i.note));
            setTitle (juce::String (i.label));
            setComponentID (juce::String (i.key));
        }

        const ui::Item item;

        // `drawn` is the wave of this preview's oscillator, for the Drawn and Wavetable types.
        void update (const synth::LayerSettings& layer, const synth::WaveData* drawn = nullptr)
        {
            const juce::String key (item.key);
            const int index = key.getTrailingIntValue() - 1;
            std::vector<float> next, behind;
            if (key == "preview.tube")
            {
                auto cycle = ui::tubePreview (layer.fx, 220);
                next = std::move (cycle.out);
                behind = std::move (cycle.in);
                // One scale for both, so the two lines can be compared.
                float peak = 0.01f;
                for (std::size_t i = 0; i < next.size(); ++i)
                    peak = juce::jmax (peak, std::abs (next[i]), std::abs (behind[i]));
                for (auto* line : { &next, &behind })
                    for (auto& v : *line)
                        v /= peak * 1.05f;
            }
            else if (key.startsWith ("preview.osc")
                && layer.osc[static_cast<std::size_t> (index)].source != synth::OscSource::analog)
            {
                const auto& osc = layer.osc[static_cast<std::size_t> (index)];
                const int frames = drawn != nullptr ? drawn->frames() : 1;
                const int frame = osc.source == synth::OscSource::wavetable
                                      ? juce::roundToInt (osc.position * static_cast<float> (frames - 1)) : 0;
                for (int i = 0; i < 121; ++i)
                    next.push_back (drawn != nullptr
                        ? static_cast<float> (drawn->samples[static_cast<std::size_t> (frame * synth::waveFrameSize
                                                              + i * (synth::waveFrameSize - 1) / 120)]) / 32767.0f
                        : std::sin (juce::MathConstants<float>::twoPi * static_cast<float> (i) / 120.0f));
            }
            else if (key.startsWith ("preview.osc"))
                next = ui::oscillatorPreview (layer.osc[static_cast<std::size_t> (index)], 121);
            else if (key.startsWith ("preview.env"))
                next = ui::envelopePreview (layer.env[static_cast<std::size_t> (index)], 220);
            else if (key.startsWith ("preview.lfo"))
                next = ui::lfoPreview (layer.lfo[static_cast<std::size_t> (index)].wave, 160);
            else
                next = ui::filterPreview (layer, index, 146);
            if (next != points || behind != underPoints)
            {
                points = std::move (next);
                underPoints = std::move (behind);
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (palette::well);
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
            if (points.size() < 2)
                return;
            const juce::String key (item.key);
            const auto area = getLocalBounds().toFloat().reduced (4.0f);
            const bool envelope = key.startsWith ("preview.env"), filter = key.startsWith ("preview.filter");
            const float low = filter ? static_cast<float> (ui::responseBottomDb) : (envelope ? 0.0f : -1.0f);
            const float high = filter ? static_cast<float> (ui::responseTopDb) : 1.0f;
            const auto yOf = [&] (float v) { return area.getBottom() - (v - low) / (high - low) * area.getHeight(); };

            g.setColour (palette::panelEdge);
            if (! envelope)
                g.drawHorizontalLine (juce::roundToInt (yOf (0.0f)), area.getX(), area.getRight());
            if (filter)
                for (double hz : { 100.0, 1000.0, 10000.0 })
                {
                    const float x = area.getX() + area.getWidth()
                                    * static_cast<float> (std::log (hz / ui::responseMinHz)
                                                          / std::log (ui::responseMaxHz / ui::responseMinHz));
                    g.drawVerticalLine (juce::roundToInt (x), area.getY(), area.getBottom());
                    drawText (g, hz < 1000.0 ? "100" : (hz < 10000.0 ? "1k" : "10k"),
                              { juce::roundToInt (x) + 2, getHeight() - 15, 30, 12 }, palette::faint, 10.5f,
                              juce::Justification::centredLeft);
                }
            const auto pathOf = [&] (const std::vector<float>& values)
            {
                juce::Path line;
                for (std::size_t i = 0; i < values.size(); ++i)
                {
                    const float x = area.getX() + area.getWidth() * static_cast<float> (i) / static_cast<float> (values.size() - 1);
                    if (i == 0) line.startNewSubPath (x, yOf (values[i]));
                    else line.lineTo (x, yOf (values[i]));
                }
                return line;
            };
            if (underPoints.size() > 1)
            {
                g.setColour (palette::faint);
                g.strokePath (pathOf (underPoints), juce::PathStrokeType (1.0f));
            }
            g.setColour (palette::accent);
            g.strokePath (pathOf (points), juce::PathStrokeType (1.6f));
        }

        const std::vector<float>& line() const noexcept        { return points; }
        const std::vector<float>& lineBehind() const noexcept  { return underPoints; }

    private:
        std::vector<float> points, underPoints;
    };

    // A button that opens something, or a greyed placeholder for a later phase.
    class PlainButton final : public juce::Button
    {
    public:
        explicit PlainButton (const ui::Item& i) : juce::Button (juce::String (i.label)), item (i)
        {
            setButtonText (juce::String (i.label));
            setTooltip (juce::String (i.note));
            setComponentID (juce::String (i.key));
            if (! i.available)
            {
                setEnabled (false);
                setTitle (juce::String (i.label) + ", unavailable. " + juce::String (i.note));
            }
        }

        const ui::Item item;
        bool current = false;                       // the open page, or the layer being edited

        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            const auto area = getLocalBounds().toFloat().reduced (1.0f);
            if (! item.available || ! isEnabled())
            {
                g.setColour (palette::panelEdge.withAlpha (0.55f));
                g.drawRoundedRectangle (area, 5.0f, 1.0f);
                drawText (g, getButtonText(), getLocalBounds().reduced (2, 0), palette::faint, 11.5f);
                return;
            }
            g.setColour (current ? palette::accentDim : (over ? palette::panelEdge : palette::control));
            g.fillRoundedRectangle (area, 5.0f);
            if (current || hasKeyboardFocus (false))
            {
                g.setColour (palette::accent);
                g.drawRoundedRectangle (area, 5.0f, 1.0f);
            }
            drawText (g, getButtonText(), getLocalBounds(), palette::text, 12.5f);
        }
    };

    // 8, 16 or 32 voices: a session setting, not a parameter.
    class PoolSelector final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        PoolSelector (const ui::Item& i, SynthProcessor& p) : item (i), synth (p)
        {
            setTitle ("Voice pool");
            setTooltip (juce::String (i.note));
            setComponentID (juce::String (i.key));
            setWantsKeyboardFocus (true);
        }

        const ui::Item item;

        void refresh()
        {
            const int now = synth.voicePool();
            if (now != shown) { shown = now; repaint(); }
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (palette::well);
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
            for (int i = 0; i < 3; ++i)
            {
                const auto cell = juce::Rectangle<int> (getWidth() * i / 3, 0, getWidth() / 3, getHeight());
                const bool on = (8 << i) == shown;
                if (on)
                {
                    g.setColour (palette::accent);
                    g.fillRoundedRectangle (cell.toFloat().reduced (2.0f), 4.0f);
                }
                drawText (g, juce::String (8 << i), cell, on ? palette::well : palette::text, 12.0f,
                          juce::Justification::centred, on);
            }
            if (hasKeyboardFocus (false))
            {
                g.setColour (palette::accent);
                g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.75f), 5.0f, 1.5f);
            }
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (getLocalBounds().contains (e.getPosition()))
                choose (8 << juce::jlimit (0, 2, e.x * 3 / juce::jmax (1, getWidth())));
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            const int code = key.getKeyCode();
            if (code == juce::KeyPress::upKey || code == juce::KeyPress::rightKey)  { choose (juce::jmin (32, shown * 2)); return true; }
            if (code == juce::KeyPress::downKey || code == juce::KeyPress::leftKey) { choose (juce::jmax (8, shown / 2)); return true; }
            if (code == juce::KeyPress::homeKey) { choose (16); return true; }
            return false;
        }

        void focusGained (FocusChangeType) override   { repaint(); }
        void focusLost (FocusChangeType) override     { repaint(); }

    private:
        void choose (int voices) { synth.setVoicePool (voices); refresh(); }
        SynthProcessor& synth;
        int shown = 16;
    };
} // namespace screen
