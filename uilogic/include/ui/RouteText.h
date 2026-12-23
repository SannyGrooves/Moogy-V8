#pragma once
// Words and row geometry for the Modulation and Library pages. No JUCE.
#include "synth/Session.h"
#include "ui/Layout.h"

#include <string>
#include <vector>

namespace ui
{
// Names shown on screen, in the order of ModSource and ModDest. "none" reads "None".
const char* sourceLabel (synth::ModSource) noexcept;
const char* destinationLabel (synth::ModDest) noexcept;

// What a depth of -100 to 100% means for this route, such as "up to +12.00 st" or
// "±2.50 oct". With a second controller it is the largest amount. Empty if unused.
std::string routeAmountText (const synth::RouteIdentity&, float depthPercent);

// Why a used route has no effect with these values; empty when it has one.
std::string routeReason (const synth::RouteIdentity&, float depthPercent, const synth::ParameterValues&, int layer = 0);

// ---------------- The route list: one row for each used slot, in slot order

constexpr int routeRowHeight = 30;
// The slots of `layer` that get a row: the used ones, and the draft's (-1: no draft), in
// slot order.
std::vector<int> routeRows (const synth::RouteTable&, int draftSlot, int layer = 0);

enum class RouteColumn { slot, source, destination, via, depth, amount, reason, remove, count };
const char* routeColumnTitle (RouteColumn) noexcept;
// A column's place in a row, from the list's left edge and the row's top.
Rect routeCell (RouteColumn) noexcept;

// ---------------- The preset list: names read down each column, then across

constexpr int presetColumns = 4, presetRowHeight = 24;
int presetRowsPerColumn (int numPresets, int visibleRows) noexcept;
// Where preset `index` goes in a list `width` wide.
Rect presetCell (int index, int numPresets, int width, int visibleRows) noexcept;
// The preset at this point, or -1.
int presetAt (int x, int y, int numPresets, int width, int visibleRows) noexcept;
} // namespace ui
