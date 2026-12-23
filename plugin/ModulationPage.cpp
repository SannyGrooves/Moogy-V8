#include "ModulationPage.h"

namespace screen
{
void RouteDepth::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    juce::Component::mouseWheelMove (e, wheel);          // up to the list, which scrolls
}

void RouteDepth::paint (juce::Graphics& g)
{
    const float alpha = isEnabled() ? 1.0f : 0.38f;
    const auto bar = getLocalBounds().withTrimmedRight (valueArea().getWidth() + 6).reduced (0, 6).toFloat();
    g.setColour (palette::well);
    g.fillRoundedRectangle (bar, 4.0f);
    const float middle = bar.getCentreX();
    const float to = bar.getX() + bar.getWidth() * parameter->getValue();
    g.setColour (palette::accent.withMultipliedAlpha (alpha));
    g.fillRect (juce::Rectangle<float> (juce::jmin (middle, to), bar.getY() + 2.0f, std::abs (to - middle), bar.getHeight() - 4.0f));
    g.setColour (palette::panelEdge);
    g.drawVerticalLine (juce::roundToInt (middle), bar.getY(), bar.getBottom());
    if (isMouseOver())
    {
        g.setColour (palette::well);
        g.fillRoundedRectangle (valueArea().toFloat(), 3.0f);
    }
    drawText (g, valueText(), valueArea(), palette::text.withMultipliedAlpha (alpha), 12.0f);
    paintFocus (g);
}

// ---------------------------------------------------------------- One row

class RouteList::Row final : public juce::Component
{
public:
    Row (RouteList& o, int slotNumber) : slot (slotNumber), owner (o)
    {
        const int depthParameter = SynthProcessor::routeDepthParameter (slot);
        ui::Item depthItem;
        depthItem.widget = ui::Widget::knob;
        depthItem.key = synth::params::table()[static_cast<std::size_t> (depthParameter)].id;
        depthItem.label = "Depth";
        depthItem.parameter = depthParameter;
        depthItem.page = ui::Page::modulation;
        depthItem.note = "Drag (Shift: fine), double-click the bar for the default, or click the value to type";
        depth = std::make_unique<RouteDepth> (depthItem, owner.synth);
        depth->onTypeRequest = [this] (ParameterControl& c) { if (owner.onTypeRequest != nullptr) owner.onTypeRequest (c); };

        const auto number = juce::String (slot + 1);
        const auto prepare = [this, &number] (juce::ComboBox& box, const char* id, const char* what, ui::RouteColumn column)
        {
            box.setComponentID (id);
            box.setTitle ("Slot " + number + " " + what);
            box.setScrollWheelEnabled (false);               // the wheel scrolls the list
            box.onChange = [this] { owner.chosen (slot); };
            box.setBounds (toJuce (ui::routeCell (column)));
            addAndMakeVisible (box);
        };
        prepare (source, "route.source", "source", ui::RouteColumn::source);
        prepare (destination, "route.dest", "destination", ui::RouteColumn::destination);
        prepare (via, "route.via", "second controller", ui::RouteColumn::via);
        // A menu entry's number is the value's number plus 1; 0 means nothing is chosen.
        via.addItem (ui::sourceLabel (synth::ModSource::none), 1);
        for (int i = 1; i < synth::numModSources; ++i)
        {
            source.addItem (ui::sourceLabel (static_cast<synth::ModSource> (i)), i + 1);
            via.addItem (ui::sourceLabel (static_cast<synth::ModSource> (i)), i + 1);
        }
        for (int i = 1; i < synth::numModDests; ++i)
            destination.addItem (ui::destinationLabel (static_cast<synth::ModDest> (i)), i + 1);
        source.setTextWhenNothingSelected ("Choose...");
        destination.setTextWhenNothingSelected ("Choose...");

        depth->setBounds (toJuce (ui::routeCell (ui::RouteColumn::depth)));
        addAndMakeVisible (*depth);

        remove.setButtonText ("Remove");
        remove.setComponentID ("route.remove");
        remove.setTitle ("Remove route " + number);
        remove.setBounds (toJuce (ui::routeCell (ui::RouteColumn::remove)));
        remove.onClick = [this] { owner.removeClicked (slot); };
        addAndMakeVisible (remove);

        setComponentID ("route.row." + number);
        setFocusContainerType (FocusContainerType::focusContainer);
    }

    synth::RouteIdentity chosenInMenus() const
    {
        const auto value = [] (const juce::ComboBox& box) { return juce::jmax (0, box.getSelectedId() - 1); };
        synth::RouteIdentity r;
        r.source = static_cast<synth::ModSource> (value (source));
        r.dest = static_cast<synth::ModDest> (value (destination));
        r.via = static_cast<synth::ModSource> (value (via));
        return r;
    }

    void setLayer (int next)
    {
        depth->bind (SynthProcessor::routeDepthParameter (slot, next));
        synced = false;
    }

    void setActivity (float next)
    {
        if (std::abs (next - activityShown) > 0.004f || (next == 0.0f) != (activityShown == 0.0f))
        {
            activityShown = next;
            repaint (toJuce (ui::routeCell (ui::RouteColumn::amount)));
        }
    }

    // Sets the menus only when the route differs from what they were last set to. A choice
    // that has been made but not yet reported by its menu is therefore never overwritten.
    void update (const synth::RouteIdentity& route, bool isDraft, const synth::ParameterValues& values)
    {
        if (! synced || ! (route == shown) || isDraft != draftRow)
        {
            const auto set = [] (juce::ComboBox& box, int value, bool noneIsAChoice)
            {
                box.setSelectedId (value > 0 || noneIsAChoice ? value + 1 : 0, juce::dontSendNotification);
            };
            set (source, static_cast<int> (route.source), false);
            set (destination, static_cast<int> (route.dest), false);
            set (via, static_cast<int> (route.via), true);
            shown = route;
            draftRow = isDraft;
            synced = true;
            repaint();
        }
        depth->setEnabled (! isDraft);
        depth->refresh (values);
        const float percent = values[static_cast<std::size_t> (depth->index)];
        const auto nextAmount = juce::String::fromUTF8 (isDraft ? "" : ui::routeAmountText (route, percent).c_str());
        const auto nextReason = isDraft ? juce::String ("New: choose a source and destination")
                                        : juce::String (ui::routeReason (route, percent, values, owner.shownLayer));
        if (nextAmount != amount || nextReason != reason)
        {
            amount = nextAmount;
            reason = nextReason;
            setDescription (reason);
            repaint();
        }
    }

    // The next update sets the menus again, whatever they show.
    void forget() noexcept                               { synced = false; }

    void paint (juce::Graphics& g) override
    {
        if ((slot % 2) != 0)
        {
            g.setColour (palette::well.withAlpha (0.35f));
            g.fillRect (getLocalBounds());
        }
        drawText (g, juce::String (slot + 1), toJuce (ui::routeCell (ui::RouteColumn::slot)).withTrimmedLeft (6),
                  palette::text, 12.5f, juce::Justification::centredLeft, true);
        drawText (g, amount, toJuce (ui::routeCell (ui::RouteColumn::amount)), palette::text, 12.0f,
                  juce::Justification::centredLeft);
        if (activityShown != 0.0f)
        {
            // From the middle: left for a negative amount, right for a positive one.
            const auto cell = toJuce (ui::routeCell (ui::RouteColumn::amount)).toFloat();
            const float middle = cell.getCentreX(), half = cell.getWidth() * 0.5f - 4.0f;
            const float to = middle + half * juce::jlimit (-1.0f, 1.0f, activityShown);
            g.setColour (palette::warning);
            g.fillRect (juce::Rectangle<float> (juce::jmin (middle, to), cell.getBottom() - 5.0f,
                                                std::abs (to - middle), 3.0f));
        }
        drawText (g, reason, toJuce (ui::routeCell (ui::RouteColumn::reason)),
                  draftRow ? palette::accent : palette::warning, 11.5f, juce::Justification::centredLeft);
    }

    void focusOfChildComponentChanged (FocusChangeType) override
    {
        if (hasKeyboardFocus (true))
            owner.showRow (*this);
    }

    const int slot;
    juce::ComboBox source, destination, via;
    std::unique_ptr<RouteDepth> depth;
    juce::TextButton remove;
    juce::String amount, reason;

private:
    RouteList& owner;
    float activityShown = 0.0f;
    synth::RouteIdentity shown {};
    bool synced = false, draftRow = false;
};

// ---------------------------------------------------------------- The list

RouteList::RouteList (const ui::Item& i, SynthProcessor& p) : item (i), synth (p)
{
    setComponentID (juce::String (i.key));
    setTitle (juce::String (i.label));
    scroller.setViewedComponent (&content, false);
    scroller.setScrollBarsShown (true, false);
    scroller.setScrollBarThickness (12);
    scroller.setSingleStepSizes (0, ui::routeRowHeight);
    scroller.setComponentID ("route.scroller");
    scroller.moved = [this] { if (onScroll != nullptr) onScroll(); };
    content.setComponentID ("route.content");
    addAndMakeVisible (scroller);
}

RouteList::~RouteList()
{
    scroller.moved = nullptr;
}

void RouteList::resized()
{
    scroller.setBounds (getLocalBounds());
    content.setSize (getWidth() - 14, juce::jmax (getHeight(), shownRows * ui::routeRowHeight));
}

void RouteList::paint (juce::Graphics& g)
{
    g.setColour (palette::well.withAlpha (0.5f));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
    if (shownRows == 0)
        drawText (g, "No routes yet. Press Add route.", getLocalBounds().removeFromTop (60), palette::quiet, 13.0f);
}

void RouteList::setLayer (int next)
{
    if (next == shownLayer || next < 0 || next >= synth::numLayers)
        return;
    shownLayer = next;
    draft = -1;
    draftChoice = {};
    setActivity (nullptr);
    for (auto& row : rows)
        if (row != nullptr)
            row->setLayer (next);
    scroller.setViewPosition (0, 0);
}

void RouteList::setActivity (const std::array<float, synth::numRoutes>* now)
{
    for (std::size_t slot = 0; slot < rows.size(); ++slot)
    {
        amounts[slot] = now != nullptr ? (*now)[slot] : 0.0f;
        if (rows[slot] != nullptr)
            rows[slot]->setActivity (amounts[slot]);
    }
}

void RouteList::refresh (const synth::ParameterValues& values)
{
    const auto table = synth.routeTable();
    const auto& mine = table[static_cast<std::size_t> (shownLayer)];
    // A draft whose slot has since been filled (undo, a preset, a project) is dropped.
    if (draft >= 0 && mine[static_cast<std::size_t> (draft)].isUsed())
        draft = -1;
    const auto wanted = ui::routeRows (table, draft, shownLayer);
    used = static_cast<int> (wanted.size()) - (draft >= 0 ? 1 : 0);

    if (static_cast<int> (wanted.size()) != shownRows)
    {
        shownRows = static_cast<int> (wanted.size());
        content.setSize (juce::jmax (0, getWidth() - 14), juce::jmax (getHeight(), shownRows * ui::routeRowHeight));
        repaint();
    }
    std::array<bool, synth::numRoutes> showing {};
    for (std::size_t position = 0; position < wanted.size(); ++position)
    {
        const auto slot = static_cast<std::size_t> (wanted[position]);
        showing[slot] = true;
        auto& row = rows[slot];
        if (row == nullptr)
        {
            row = std::make_unique<Row> (*this, static_cast<int> (slot));
            row->setLayer (shownLayer);
            content.addChildComponent (*row);
        }
        row->setBounds (0, static_cast<int> (position) * ui::routeRowHeight, content.getWidth(), ui::routeRowHeight);
        const bool isDraft = static_cast<int> (slot) == draft;
        row->update (isDraft ? draftChoice : mine[slot], isDraft, values);
        row->setVisible (true);
    }
    for (std::size_t slot = 0; slot < rows.size(); ++slot)
        if (rows[slot] != nullptr && ! showing[slot] && rows[slot]->isVisible())
        {
            rows[slot]->setVisible (false);              // kept, never destroyed: see the header
            rows[slot]->forget();
        }
}

juce::String RouteList::addProblem() const
{
    if (draft >= 0)
        return "First choose a source and destination for the new route in slot " + juce::String (draft + 1)
               + ", or remove it";
    if (used >= synth::numRoutes)
        return "All 64 routes are in use, so no more can be added";
    return {};
}

juce::String RouteList::countText() const
{
    juce::String s = "Routes in use: " + juce::String (used) + " of " + juce::String (synth::numRoutes) + ".";
    const auto problem = addProblem();
    if (problem.isNotEmpty())
        s << "   " << problem << ".";
    return s;
}

bool RouteList::startDraft()
{
    if (draft >= 0)
        return false;
    const int slot = synth.lowestFreeRouteSlot (shownLayer);
    if (slot < 0)
        return false;
    draft = slot;
    draftChoice = {};
    if (rows[static_cast<std::size_t> (slot)] != nullptr)
        rows[static_cast<std::size_t> (slot)]->forget();
    if (onChange != nullptr)
        onChange();
    if (auto& row = rows[static_cast<std::size_t> (slot)])
        showRow (*row);
    return true;
}

bool RouteList::cancelDraft()
{
    if (draft < 0)
        return false;
    draft = -1;
    draftChoice = {};
    if (onChange != nullptr)
        onChange();
    return true;
}

void RouteList::chosen (int slot)
{
    auto& row = rows[static_cast<std::size_t> (slot)];
    if (row == nullptr || ! row->isVisible())
        return;
    const auto next = row->chosenInMenus();
    if (slot == draft)
    {
        draftChoice = next;
        if (next.isUsed())
        {
            draft = -1;
            synth.addRoute (slot, next, shownLayer);     // one undo step, depth 0%
            row->forget();
        }
    }
    else if (! synth.changeRoute (slot, next, shownLayer))   // the same route, or no longer there
        row->forget();
    if (onChange != nullptr)
        onChange();
}

void RouteList::removeClicked (int slot)
{
    if (slot == draft)
    {
        cancelDraft();
        return;
    }
    synth.removeRoute (slot, shownLayer);
    if (onChange != nullptr)
        onChange();
}

void RouteList::showRow (const Row& row)
{
    const int top = scroller.getViewPositionY(), height = scroller.getViewHeight();
    if (row.getY() < top)
        scroller.setViewPosition (0, row.getY());
    else if (row.getBottom() > top + height)
        scroller.setViewPosition (0, row.getBottom() - height);
}

int RouteList::scrollPosition() const                    { return scroller.getViewPositionY(); }
} // namespace screen
