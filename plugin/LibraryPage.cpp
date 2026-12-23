#include "LibraryPage.h"

namespace screen
{
class PresetList::Names final : public juce::Component
{
public:
    explicit Names (PresetList& o) : owner (o)
    {
        setWantsKeyboardFocus (true);
        setRepaintsOnMouseActivity (true);
        setComponentID ("library.names");
        setTitle ("Presets");
    }

    int highlighted = -1;

    int visibleRows() const noexcept   { return juce::jmax (1, owner.getHeight() / ui::presetRowHeight); }

    void paint (juce::Graphics& g) override
    {
        const int n = owner.names.size();
        const auto mouse = getMouseXYRelative();
        const int under = isMouseOver() ? ui::presetAt (mouse.x, mouse.y, n, getWidth(), visibleRows()) : -1;
        const auto clip = g.getClipBounds();
        for (int i = 0; i < n; ++i)
        {
            const auto cell = toJuce (ui::presetCell (i, n, getWidth(), visibleRows()));
            if (! cell.intersects (clip))
                continue;
            const bool loaded = owner.names[i] == owner.current;
            if (loaded || i == under)
            {
                g.setColour (loaded ? palette::accentDim : palette::control);
                g.fillRoundedRectangle (cell.toFloat().reduced (2.0f, 1.0f), 4.0f);
            }
            if (i == highlighted && hasKeyboardFocus (false))
            {
                g.setColour (palette::accent);
                g.drawRoundedRectangle (cell.toFloat().reduced (2.0f, 1.0f), 4.0f, 1.2f);
            }
            const auto flag = static_cast<std::size_t> (i) < owner.flags.size() ? owner.flags[static_cast<std::size_t> (i)] : 0;
            if ((flag & 1) != 0)
            {
                juce::Path star;
                star.addStar ({ static_cast<float> (cell.getX() + 13), static_cast<float> (cell.getCentreY()) }, 5, 2.4f, 5.6f);
                g.setColour (palette::accent);
                g.fillPath (star);
            }
            // The note takes the right part of the cell, the name the rest.
            auto inside = cell.reduced (9, 0).withTrimmedLeft (13);
            const auto note = i < owner.notes.size() ? owner.notes[i] : juce::String();
            if (note.isNotEmpty())
                drawText (g, note, inside.removeFromRight (inside.getWidth() * 2 / 5), palette::faint, 10.5f,
                          juce::Justification::centredRight);
            drawText (g, owner.names[i], inside, palette::text, 12.5f, juce::Justification::centredLeft, loaded);
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.getDistanceFromDragStart() > 4)
            return;
        const int at = ui::presetAt (e.x, e.y, owner.names.size(), getWidth(), visibleRows());
        if (at >= 0)
            choose (at);
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        const int n = owner.names.size();
        if (n == 0)
            return false;
        const int code = key.getKeyCode();
        const int column = ui::presetRowsPerColumn (n, visibleRows());
        int move = 0;
        if (code == juce::KeyPress::upKey)         move = -1;
        else if (code == juce::KeyPress::downKey)  move = 1;
        else if (code == juce::KeyPress::leftKey)  move = -column;
        else if (code == juce::KeyPress::rightKey) move = column;
        else if (code == juce::KeyPress::returnKey && highlighted >= 0)  { choose (highlighted); return true; }
        else return false;
        highlight (highlighted < 0 ? 0 : juce::jlimit (0, n - 1, highlighted + move));
        return true;
    }

    void highlight (int index)
    {
        highlighted = index;
        if (index >= 0)
        {
            const auto flag = static_cast<std::size_t> (index) < owner.flags.size() ? owner.flags[static_cast<std::size_t> (index)] : 0;
            setDescription (owner.names[index] + ((flag & 2) != 0 ? ", factory sound" : "") + ((flag & 1) != 0 ? ", favorite" : ""));
            const auto cell = ui::presetCell (index, owner.names.size(), getWidth(), visibleRows());
            const int top = owner.scroller.getViewPositionY(), height = owner.scroller.getViewHeight();
            if (cell.y < top)
                owner.scroller.setViewPosition (0, cell.y);
            else if (cell.y + cell.h > top + height)
                owner.scroller.setViewPosition (0, cell.y + cell.h - height);
        }
        repaint();
    }

    void focusGained (FocusChangeType) override   { repaint(); }
    void focusLost (FocusChangeType) override     { repaint(); }

private:
    void choose (int index)
    {
        highlighted = index;
        const auto name = owner.names[index];                 // loading may change the list
        if (owner.onChoose != nullptr)
            owner.onChoose (name);
    }

    PresetList& owner;
};

PresetList::PresetList (const ui::Item& i) : item (i), content (std::make_unique<Names> (*this))
{
    setComponentID (juce::String (i.key));
    setTitle (juce::String (i.label));
    scroller.setViewedComponent (content.get(), false);
    scroller.setScrollBarsShown (true, false);
    scroller.setScrollBarThickness (12);
    scroller.setSingleStepSizes (0, ui::presetRowHeight);
    scroller.setComponentID ("library.scroller");
    addAndMakeVisible (scroller);
}

PresetList::~PresetList() = default;

void PresetList::setEntries (const juce::StringArray& next, std::vector<int> nextFlags, const juce::StringArray& nextNotes)
{
    if (next != names)
    {
        names = next;
        content->highlighted = -1;
        scroller.setViewPosition (0, 0);
    }
    flags = std::move (nextFlags);
    notes = nextNotes;
    resized();
}

void PresetList::setCurrent (const juce::String& name)
{
    if (name != current)
    {
        current = name;
        content->repaint();
    }
}

void PresetList::resized()
{
    scroller.setBounds (getLocalBounds());
    const int rows = ui::presetRowsPerColumn (names.size(), content->visibleRows());
    content->setSize (juce::jmax (0, getWidth() - 14), juce::jmax (getHeight(), rows * ui::presetRowHeight));
    content->repaint();
}

NameBox::NameBox (const ui::Item& i) : item (i)
{
    setComponentID (juce::String (i.key));
    editor.setComponentID (juce::String (i.key) + ".editor");
    editor.setTitle (juce::String (i.label));
    editor.setTooltip (juce::String (i.note));
    editor.setFont (font (13.0f));
    editor.setTextToShowWhenEmpty (i.key == "library.search" ? "Search names and tags"
                                   : i.key == "library.tags" ? "Tags, separated by commas" : "New preset name",
                                   palette::faint);
    editor.setInputRestrictions (200);                    // the real limit has its own message
    addAndMakeVisible (editor);
}

// ---------------------------------------------------------------- The box over the page

Overlay::Overlay()
{
    setComponentID ("overlay");
    setWantsKeyboardFocus (true);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    for (int i = 0; i < static_cast<int> (buttons.size()); ++i)
    {
        buttons[static_cast<std::size_t> (i)].onClick = [this, i] { choose (i); };
        addChildComponent (buttons[static_cast<std::size_t> (i)]);
    }
    reportBox.setComponentID ("overlay.report");
    reportBox.setMultiLine (true, true);
    reportBox.setReadOnly (true);
    reportBox.setCaretVisible (false);
    reportBox.setScrollbarsShown (true);
    reportBox.setFont (font (13.0f));
    reportBox.setTitle ("Report");
    addChildComponent (reportBox);
}

juce::Rectangle<int> Overlay::box() const
{
    return reportBox.isVisible() ? juce::Rectangle<int> (200, 90, 1000, 640)
                                 : juce::Rectangle<int> (400, 290, 600, 210);
}

void Overlay::show (const juce::String& title, const juce::String& message, std::vector<Choice> choices,
                    const juce::String& report)
{
    heading = title;
    text = message;
    current = std::move (choices);
    jassert (current.size() >= 1 && current.size() <= buttons.size());
    reportBox.setVisible (report.isNotEmpty());
    reportBox.setText (report, false);
    const auto area = box();
    if (reportBox.isVisible())
    {
        reportBox.setBounds (area.withTrimmedTop (110).withTrimmedBottom (62).reduced (20, 0));
        reportBox.moveCaretToTop (false);
    }
    const int n = static_cast<int> (juce::jmin (current.size(), buttons.size()));
    for (int i = 0; i < static_cast<int> (buttons.size()); ++i)
    {
        auto& b = buttons[static_cast<std::size_t> (i)];
        b.setVisible (i < n);
        if (i >= n)
            continue;
        b.setButtonText (current[static_cast<std::size_t> (i)].label);
        b.setComponentID (current[static_cast<std::size_t> (i)].id);
        b.setBounds (area.getRight() - 20 - (n - i) * 130 + 10, area.getBottom() - 46, 120, 30);
    }
    setVisible (true);
    toFront (false);
    grabKeyboardFocus();
    repaint();
}

void Overlay::choose (int index)
{
    if (! isVisible() || index < 0 || index >= static_cast<int> (current.size()))
        return;
    const auto action = current[static_cast<std::size_t> (index)].action;   // a copy: it may show the box again
    setVisible (false);
    if (action != nullptr)
        action();
}

bool Overlay::dismiss()
{
    if (! isVisible())
        return false;
    choose (static_cast<int> (current.size()) - 1);
    return true;
}

bool Overlay::keyPressed (const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::escapeKey)
        return dismiss();
    return key.getKeyCode() != juce::KeyPress::tabKey;    // keys do not reach the page behind
}

void Overlay::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.6f));
    const auto area = box();
    g.setColour (palette::panel);
    g.fillRoundedRectangle (area.toFloat(), 8.0f);
    g.setColour (palette::accent);
    g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 8.0f, 1.0f);
    drawText (g, heading, area.withHeight (44).reduced (20, 8), palette::text, 17.0f, juce::Justification::centredLeft, true);
    drawText (g, text, area.withTrimmedTop (46).withHeight (reportBox.isVisible() ? 56 : 100).reduced (20, 0),
              palette::text, 13.0f, juce::Justification::topLeft);
}
} // namespace screen
