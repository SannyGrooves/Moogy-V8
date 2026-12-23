#pragma once
// The route list on the Modulation page (docs/PHASE_3_PLAN.md section 1): one row for
// each used slot of the edited layer, in slot order, and at most one unfinished "draft" row.
#include "ScreenWidgets.h"
#include "ui/RouteText.h"

#include <array>

namespace screen
{
// A route's depth: a bar to drag, then its value to click and type. The mouse wheel is
// left to the list, so that scrolling cannot change a depth by accident.
class RouteDepth final : public DragControl
{
public:
    using DragControl::DragControl;

    juce::Rectangle<int> valueArea() const override  { return getLocalBounds().removeFromRight (74); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void paint (juce::Graphics&) override;
};

class RouteList final : public juce::Component
{
public:
    RouteList (const ui::Item&, SynthProcessor&);
    ~RouteList() override;

    const ui::Item item;
    std::function<void (ParameterControl&)> onTypeRequest;
    std::function<void()> onScroll;                      // the rows moved
    std::function<void()> onChange;                      // a route or the draft changed

    void refresh (const synth::ParameterValues&);
    void setLayer (int);                                 // the layer whose routes are listed
    int layer() const noexcept                           { return shownLayer; }
    // Phase 4: each route's source x depth now, -1 to 1; nullptr clears the bars.
    void setActivity (const std::array<float, synth::numRoutes>*);
    float activity (int slot) const noexcept             { return amounts[static_cast<std::size_t> (slot)]; }
    bool startDraft();                                   // false: all slots used, or a draft exists
    bool cancelDraft();                                  // false: there was none
    int draftSlot() const noexcept                       { return draft; }
    juce::String countText() const;                      // for the line under the list
    juce::String addProblem() const;                     // why Add is unavailable, or empty
    int scrollPosition() const;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Row;
    struct Scroller final : juce::Viewport
    {
        std::function<void()> moved;
        void visibleAreaChanged (const juce::Rectangle<int>&) override   { if (moved != nullptr) moved(); }
    };

    void chosen (int slot);
    void removeClicked (int slot);
    void showRow (const Row&);

    SynthProcessor& synth;
    juce::Component content;
    Scroller scroller;
    std::array<std::unique_ptr<Row>, synth::numRoutes> rows;   // made when first needed, then kept
    int draft = -1, used = 0, shownRows = 0, shownLayer = 0;
    std::array<float, synth::numRoutes> amounts {};
    synth::RouteIdentity draftChoice {};
};
} // namespace screen
