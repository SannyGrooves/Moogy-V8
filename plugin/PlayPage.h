#pragma once
// The Play page's own parts (docs/PHASE_22_24_PLAN.md, Phase 24): the X/Y pad, the two
// wheels, the list of MIDI CC mappings, and the layer that lets a click pick the control
// to learn. Used only by PluginEditor.cpp.
#include "ScreenWidgets.h"

#include <functional>

namespace screen
{
// Two parameters at once: X from left to right, Y from bottom to top. A drag is one undo
// step for both; a double-click centres both. A click that does not move changes nothing,
// so that a double-click stays one step.
class XYPad final : public juce::Component, public juce::SettableTooltipClient
{
public:
    XYPad (const ui::Item& i, SynthProcessor& p)
        : item (i), synth (p),
          indexX (synth::params::indexOf ("global_xy_x")), indexY (synth::params::indexOf ("global_xy_y"))
    {
        setTitle ("X/Y pad. Arrows move it, Home centres it");
        setTooltip (juce::String (i.note));
        setComponentID (juce::String (i.key));
        setWantsKeyboardFocus (true);
    }

    ~XYPad() override
    {
        if (dragging)
            synth.endPadDrag();
    }

    const ui::Item item;

    // `usedX` and `usedY`: whether a route takes that pad source.
    void refresh (bool usedX, bool usedY)
    {
        const float nextX = synth.parameter (indexX).getValue(), nextY = synth.parameter (indexY).getValue();
        if (nextX == x && nextY == y && usedX == routedX && usedY == routedY && shownOnce)
            return;
        x = nextX;
        y = nextY;
        routedX = usedX;
        routedY = usedY;
        shownOnce = true;
        setDescription (stateText() + " " + valueText());
        repaint();
    }

    // What the pad does now. The screen writes it on the pad.
    juce::String stateText() const
    {
        if (routedX && routedY) return "Pad X and Pad Y are routed";
        if (routedX)            return "Only Pad X is routed: up and down do nothing";
        if (routedY)            return "Only Pad Y is routed: left and right do nothing";
        return "No effect yet: no route uses Pad X or Pad Y";
    }

    juce::String valueText() const
    {
        const auto text = [this] (int index)
        {
            return juce::String (ui::formatValue (synth.parameter (index).details(), synth.parameter (index).plainValue()));
        };
        return "X " + text (indexX) + "   Y " + text (indexY);
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (1.0f);
        const bool used = routedX || routedY;
        g.setColour (palette::well);
        g.fillRoundedRectangle (area, 8.0f);
        g.setColour (palette::panelEdge);
        g.drawRoundedRectangle (area, 8.0f, 1.0f);
        const auto space = field();
        g.drawHorizontalLine (juce::roundToInt (space.getCentreY()), space.getX(), space.getRight());
        g.drawVerticalLine (juce::roundToInt (space.getCentreX()), space.getY(), space.getBottom());

        const juce::Point<float> at (space.getX() + x * space.getWidth(), space.getBottom() - y * space.getHeight());
        const auto colour = used ? palette::accent : palette::faint;
        g.setColour (colour.withAlpha (0.35f));
        g.drawLine (at.x, space.getY(), at.x, space.getBottom(), 1.0f);
        g.drawLine (space.getX(), at.y, space.getRight(), at.y, 1.0f);
        g.setColour (colour);
        g.fillEllipse (juce::Rectangle<float> (18.0f, 18.0f).withCentre (at));
        g.setColour (palette::text);
        g.drawEllipse (juce::Rectangle<float> (18.0f, 18.0f).withCentre (at), 1.5f);

        drawText (g, stateText(), getLocalBounds().removeFromTop (26).reduced (8, 4),
                  used ? palette::quiet : palette::warning, 12.5f);
        drawText (g, valueText(), getLocalBounds().removeFromBottom (24).reduced (8, 3), palette::text, 12.5f);
        if (hasKeyboardFocus (false))
        {
            g.setColour (palette::accent);
            g.drawRoundedRectangle (area, 8.0f, 1.5f);
        }
    }

    void mouseDown (const juce::MouseEvent&) override  { dragging = false; }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging)
        {
            if (e.getDistanceFromDragStart() < 2)
                return;
            dragging = true;
            synth.beginPadDrag();
        }
        const auto space = field();
        synth.continuePadDrag (juce::jlimit (0.0f, 1.0f, (e.position.x - space.getX()) / space.getWidth()),
                               juce::jlimit (0.0f, 1.0f, (space.getBottom() - e.position.y) / space.getHeight()));
        refresh (routedX, routedY);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging)
            synth.endPadDrag();
        dragging = false;
    }

    void mouseDoubleClick (const juce::MouseEvent&) override  { centre(); }

    bool keyPressed (const juce::KeyPress& key) override
    {
        const int code = key.getKeyCode();
        const bool fine = key.getModifiers().isShiftDown();
        const auto step = [this, fine] (int index, int direction)
        {
            const auto& p = synth.parameter (index);
            synth.editParameter (index, static_cast<float> (ui::stepBy (p.details(), p.getValue(), direction, fine)),
                                 true, juce::Time::getMillisecondCounterHiRes() / 1000.0);
            refresh (routedX, routedY);
        };
        if (code == juce::KeyPress::leftKey)  { step (indexX, -1); return true; }
        if (code == juce::KeyPress::rightKey) { step (indexX, 1);  return true; }
        if (code == juce::KeyPress::downKey)  { step (indexY, -1); return true; }
        if (code == juce::KeyPress::upKey)    { step (indexY, 1);  return true; }
        if (code == juce::KeyPress::homeKey)  { centre(); return true; }
        return false;
    }

    void focusGained (FocusChangeType) override   { repaint(); }
    void focusLost (FocusChangeType) override     { repaint(); }

    void centre()
    {
        if (! dragging)
            synth.beginPadDrag();
        dragging = false;
        synth.continuePadDrag (0.5f, 0.5f);
        synth.endPadDrag ("Centre XY pad");
        refresh (routedX, routedY);
    }

    // Where the dot can go, inside the edge and clear of the two lines of text.
    juce::Rectangle<float> field() const    { return getLocalBounds().toFloat().reduced (14.0f, 30.0f); }

private:
    SynthProcessor& synth;
    const int indexX, indexY;
    float x = 0.5f, y = 0.5f;
    bool routedX = false, routedY = false, dragging = false, shownOnce = false;
};

// A pitch or mod wheel. It acts like the MIDI wheel. The pitch wheel returns to the
// centre when it is let go. Nothing here is saved or undone.
class Wheel final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Wheel (const ui::Item& i, SynthProcessor& p, bool isPitch) : item (i), pitch (isPitch), synth (p)
    {
        setTitle (juce::String (isPitch ? "Pitch wheel. Up and down bend, Home centres" : "Mod wheel. Up and down move it"));
        setTooltip (juce::String (i.note));
        setComponentID (juce::String (i.key));
        setWantsKeyboardFocus (true);
    }

    ~Wheel() override  { springBack(); }

    const ui::Item item;
    const bool pitch;                      // -1 to 1; the mod wheel is 0 to 1

    float value() const noexcept           { return shown; }

    // What the engine says the wheel is at, from the screen or from MIDI. While this
    // wheel is held it keeps its own value.
    void follow (float engineValue)
    {
        if (! held)
            display (engineValue);
    }

    void move (float next)
    {
        next = juce::jlimit (pitch ? -1.0f : 0.0f, 1.0f, next);
        if (pitch) synth.setPitchWheel (next);
        else       synth.setModWheel (next);
        display (next);
    }

    void mouseDown (const juce::MouseEvent& e) override  { held = true; move (valueAt (e.position.y)); }
    void mouseDrag (const juce::MouseEvent& e) override  { if (held) move (valueAt (e.position.y)); }
    void mouseUp (const juce::MouseEvent&) override      { springBack(); held = false; }

    bool keyPressed (const juce::KeyPress& key) override
    {
        const int code = key.getKeyCode();
        const float step = key.getModifiers().isShiftDown() ? 0.01f : 0.05f;
        if (code == juce::KeyPress::upKey)   { bentByKeys = true; move (shown + step); return true; }
        if (code == juce::KeyPress::downKey) { bentByKeys = true; move (shown - step); return true; }
        if (code == juce::KeyPress::homeKey) { move (0.0f); return true; }
        return false;
    }

    void focusGained (FocusChangeType) override   { repaint(); }
    void focusLost (FocusChangeType) override
    {
        // A bend made with the keyboard is let go when the focus leaves.
        if (pitch && shown != 0.0f && bentByKeys)
            move (0.0f);
        bentByKeys = false;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (palette::well);
        g.fillRoundedRectangle (area, 8.0f);
        const auto travel = getLocalBounds().toFloat().reduced (8.0f, 30.0f);
        const float position = pitch ? 0.5f + 0.5f * shown : shown;
        const float handle = travel.getBottom() - position * travel.getHeight();
        const float zero = pitch ? travel.getCentreY() : travel.getBottom();
        g.setColour (palette::accentDim);
        g.fillRect (juce::Rectangle<float> (travel.getCentreX() - 3.0f, juce::jmin (zero, handle), 6.0f, std::abs (zero - handle)));
        g.setColour (palette::accent);
        g.fillRoundedRectangle (juce::Rectangle<float> (travel.getWidth(), 14.0f).withCentre ({ travel.getCentreX(), handle }), 4.0f);
        drawText (g, juce::String (item.label), getLocalBounds().removeFromBottom (22), palette::quiet, 12.0f);
        drawText (g, juce::String (juce::roundToInt (shown * 100.0f)) + "%", getLocalBounds().removeFromTop (22),
                  palette::text, 12.0f);
        if (hasKeyboardFocus (false))
        {
            g.setColour (palette::accent);
            g.drawRoundedRectangle (area, 8.0f, 1.5f);
        }
    }

private:
    float valueAt (float atY) const
    {
        const auto travel = getLocalBounds().toFloat().reduced (8.0f, 30.0f);
        const float position = juce::jlimit (0.0f, 1.0f, (travel.getBottom() - atY) / travel.getHeight());
        return pitch ? position * 2.0f - 1.0f : position;
    }

    void springBack()
    {
        if (pitch && held)
            move (0.0f);
    }

    void display (float next)
    {
        if (std::abs (next - shown) > 0.0005f || (next == 0.0f && shown != 0.0f))
        {
            shown = next;
            setDescription (juce::String (juce::roundToInt (next * 100.0f)) + " percent");
            repaint();
        }
    }

    SynthProcessor& synth;
    float shown = 0.0f;
    bool held = false, bentByKeys = false;
};

// Each controller and the control it moves, with a Remove button on every row.
class MappingList final : public juce::Component, public juce::SettableTooltipClient
{
public:
    MappingList (const ui::Item& i, SynthProcessor& p) : item (i), synth (p), content (*this)
    {
        setTitle ("MIDI CC mappings. Arrows choose a row, Delete removes it");
        setTooltip (juce::String (i.note));
        setComponentID (juce::String (i.key));
        setWantsKeyboardFocus (true);
        scroller.setViewedComponent (&content, false);
        scroller.setScrollBarsShown (true, false);
        scroller.setWantsKeyboardFocus (false);
        addAndMakeVisible (scroller);
    }

    const ui::Item item;
    std::function<void()> onChange;

    void refresh()
    {
        const auto now = synth.controllerMappings();
        if (now == table && shownOnce)
            return;
        table = now;
        shownOnce = true;
        chosen = juce::jlimit (0, juce::jmax (0, table.count - 1), chosen);
        resizeContent();
        setDescription (table.count == 0 ? juce::String ("No mappings") : rowText (chosen));
        content.repaint();
        repaint();
    }

    int rows() const noexcept                { return table.count; }

    juce::String rowText (int row) const
    {
        if (row < 0 || row >= table.count)
            return {};
        const auto& m = table.items[static_cast<std::size_t> (row)];
        return "CC " + juce::String (m.controller) + ", channel " + juce::String (m.channel) + "  moves  "
               + juce::String (synth::params::table()[static_cast<std::size_t> (m.parameter)].name);
    }

    // The Remove button of a row, in the coordinates of the list's contents.
    juce::Rectangle<int> removeArea (int row) const
    {
        return { content.getWidth() - 84, row * ui::mappingRowHeight + 2, 78, ui::mappingRowHeight - 4 };
    }
    juce::Component& contentForTests() noexcept   { return content; }

    void removeRow (int row)
    {
        if (row < 0 || row >= table.count)
            return;
        synth.removeMapping (table.items[static_cast<std::size_t> (row)].parameter);
        refresh();
        if (onChange != nullptr)
            onChange();
    }

    void resized() override                  { scroller.setBounds (getLocalBounds()); resizeContent(); }

    void paintOverChildren (juce::Graphics& g) override
    {
        if (table.count == 0)
            drawText (g, "No mappings. Press CC learn in the header, click a control, then move a hardware knob.",
                      getLocalBounds().reduced (20, 20).removeFromTop (60), palette::quiet, 12.5f);
        if (hasKeyboardFocus (false))
        {
            g.setColour (palette::accent);
            g.drawRect (getLocalBounds(), 1);
        }
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        const int code = key.getKeyCode();
        if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
        {
            chosen = juce::jlimit (0, juce::jmax (0, table.count - 1), chosen + (code == juce::KeyPress::upKey ? -1 : 1));
            scroller.setViewPosition (0, juce::jlimit (juce::jmax (0, (chosen + 1) * ui::mappingRowHeight - getHeight()),
                                                       chosen * ui::mappingRowHeight, scroller.getViewPositionY()));
            setDescription (rowText (chosen));
            content.repaint();
            return true;
        }
        if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
        {
            removeRow (chosen);
            return true;
        }
        return false;
    }

    void focusGained (FocusChangeType) override   { repaint(); content.repaint(); }
    void focusLost (FocusChangeType) override     { repaint(); content.repaint(); }

private:
    struct Content final : juce::Component
    {
        explicit Content (MappingList& o) : owner (o) {}

        void paint (juce::Graphics& g) override
        {
            for (int row = 0; row < owner.table.count; ++row)
            {
                const juce::Rectangle<int> line (0, row * ui::mappingRowHeight, getWidth(), ui::mappingRowHeight);
                g.setColour (row == owner.chosen && owner.hasKeyboardFocus (false) ? palette::accentDim
                             : (row % 2 == 0 ? palette::well : palette::panel));
                g.fillRect (line);
                drawText (g, owner.rowText (row), line.reduced (8, 0).withTrimmedRight (86), palette::text, 12.5f,
                          juce::Justification::centredLeft);
                const auto button = owner.removeArea (row);
                g.setColour (palette::control);
                g.fillRoundedRectangle (button.toFloat(), 4.0f);
                drawText (g, "Remove", button, palette::text, 12.0f);
            }
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            const int row = e.y / ui::mappingRowHeight;
            if (e.mouseWasClicked() && owner.removeArea (row).contains (e.getPosition()))
                owner.removeRow (row);
        }

        MappingList& owner;
    };

    void resizeContent()
    {
        content.setSize (juce::jmax (1, getWidth() - scroller.getScrollBarThickness()),
                         juce::jmax (getHeight(), table.count * ui::mappingRowHeight));
    }

    SynthProcessor& synth;
    synth::controllers::Table table {};
    int chosen = 0;
    bool shownOnce = false;
    Content content;
    juce::Viewport scroller;                 // after `content`: destroyed first
};

// Lies over the page while CC learn waits. Over a control it takes the click, which
// picks that control instead of changing it. Everywhere else clicks go through, so the
// page and layer buttons still work.
class LearnLayer final : public juce::Component, public juce::SettableTooltipClient
{
public:
    LearnLayer()
    {
        setComponentID ("learn.layer");
        setTooltip ("CC learn: click a control, then move a hardware controller. Escape cancels");
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
    }

    // The control at a point of the page, if there is one.
    std::function<ParameterControl* (juce::Point<int>)> controlAt;
    std::function<void (ParameterControl&)> onPick;

    // What to outline: every control that can be picked, and the one waiting.
    void setOutlines (std::vector<juce::Rectangle<int>> all, juce::Rectangle<int> waiting)
    {
        if (all != outlines || waiting != armed)
        {
            outlines = std::move (all);
            armed = waiting;
            repaint();
        }
    }

    bool hitTest (int atX, int atY) override
    {
        return controlAt != nullptr && controlAt ({ atX, atY }) != nullptr;
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked())
            pickAt (e.getPosition());
    }

    void pickAt (juce::Point<int> at)
    {
        if (controlAt != nullptr && onPick != nullptr)
            if (auto* control = controlAt (at))
                onPick (*control);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (palette::warning.withAlpha (0.45f));
        for (const auto& area : outlines)
            g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 4.0f, 1.0f);
        if (! armed.isEmpty())
        {
            g.setColour (palette::warning);
            g.drawRoundedRectangle (armed.toFloat().reduced (1.0f), 4.0f, 2.5f);
        }
    }

private:
    std::vector<juce::Rectangle<int>> outlines;
    juce::Rectangle<int> armed;
};
} // namespace screen
