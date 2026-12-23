#include "ui/RouteText.h"

#include <cmath>
#include <cstdio>

namespace ui
{
using synth::ModDest;
using synth::ModSource;

const char* sourceLabel (ModSource s) noexcept
{
    static const char* const names[] = { "None", "Envelope 1", "Envelope 2", "Envelope 3", "LFO 1", "LFO 2", "LFO 3", "LFO 4",
                                         "Velocity", "Key", "Mod wheel", "Pitch bend", "Channel pressure", "Poly pressure",
                                         "Pad X", "Pad Y" };
    static_assert (sizeof (names) / sizeof (names[0]) == synth::numModSources, "label every source");
    const int i = static_cast<int> (s);
    return i >= 0 && i < synth::numModSources ? names[i] : names[0];
}

const char* destinationLabel (ModDest d) noexcept
{
    static const char* const names[] = { "None", "Osc 1 pitch", "Osc 2 pitch", "Osc 3 pitch", "Osc 1 shape", "Osc 2 shape",
        "Osc 3 shape", "Osc 1 width", "Osc 2 width", "Osc 3 width", "Osc 1 level", "Osc 2 level", "Osc 3 level",
        "Noise level", "Mixer drive", "SVF cutoff", "Ladder cutoff", "SVF resonance", "Ladder resonance",
        "Amp level", "Pan", "LFO 1 rate", "LFO 2 rate", "LFO 3 rate", "LFO 4 rate",
        "Osc 1 position", "Osc 2 position", "Osc 3 position", "Osc 1 FM", "Osc 2 FM", "Osc 3 FM" };
    static_assert (sizeof (names) / sizeof (names[0]) == synth::numModDests, "label every destination");
    const int i = static_cast<int> (d);
    return i >= 0 && i < synth::numModDests ? names[i] : names[0];
}

std::string routeAmountText (const synth::RouteIdentity& route, float depthPercent)
{
    if (! route.isUsed())
        return {};
    const double d = std::abs (static_cast<double> (depthPercent)) / 100.0;
    double most = 100.0 * d;
    const char* unit = " points";
    int decimals = 1;
    const ModDest to = route.dest;
    if (to >= ModDest::osc1Pitch && to <= ModDest::osc3Pitch)       { most = 24.0 * d; unit = " st"; decimals = 2; }
    else if (to == ModDest::svfCutoff || to == ModDest::ladderCutoff || (to >= ModDest::lfo1Rate && to <= ModDest::lfo4Rate))
                                                                    { most = 5.0 * d; unit = " oct"; decimals = 2; }
    else if (to >= ModDest::osc1Width && to <= ModDest::osc3Width)  { most = 45.0 * d; }
    else if (to == ModDest::ampLevel)                               { unit = "% gain"; }

    char number[32];
    std::snprintf (number, sizeof (number), "%.*f", decimals, most);
    for (char* c = number; *c != 0; ++c)
        if (*c == ',') *c = '.';                       // the same in every language
    if (synth::isTwoSided (route.source))
        return std::string ("\xc2\xb1") + number + unit;
    return std::string (depthPercent < 0.0f ? "up to -" : "up to +") + number + unit;
}

std::string routeReason (const synth::RouteIdentity& route, float depthPercent, const synth::ParameterValues& values,
                         int layer)
{
    if (! route.isUsed())
        return {};
    if (depthPercent == 0.0f)
        return "No effect: depth is 0%";
    const auto value = [&values, layer] (const std::string& id)
    {
        const int i = synth::params::indexOf ("l" + std::to_string (layer + 1) + id.substr (2));
        return i < 0 ? 0.0f : values[static_cast<std::size_t> (i)];
    };
    const int to = static_cast<int> (route.dest);
    const auto oscillator = [to] (ModDest first)
    {
        const int o = to - static_cast<int> (first);
        return o >= 0 && o < synth::numOscillators ? o + 1 : 0;
    };
    for (const ModDest first : { ModDest::osc1Shape, ModDest::osc1Width })
        if (const int o = oscillator (first))
            if (value ("l1_osc" + std::to_string (o) + "_type") != 0.0f)
                return "No effect: oscillator " + std::to_string (o) + " reads a wave table";
    if (const int o = oscillator (ModDest::osc1Position))
        if (value ("l1_osc" + std::to_string (o) + "_type") == 0.0f)
            return "No effect: oscillator " + std::to_string (o) + " is analog";
    if (const int o = oscillator (ModDest::osc1Fm))
        if (value ("l1_osc" + std::to_string (o) + "_fm_from") == 0.0f)
            return "No effect: oscillator " + std::to_string (o) + " has no FM source";
    if (const int o = oscillator (ModDest::osc1Shape))
        if (value ("l1_osc" + std::to_string (o) + "_wave") != 0.0f)
            return "No effect: oscillator " + std::to_string (o) + " is not a triangle";
    if (const int o = oscillator (ModDest::osc1Width))
        if (value ("l1_osc" + std::to_string (o) + "_wave") != 2.0f)
            return "No effect: oscillator " + std::to_string (o) + " is not a pulse";
    if ((route.dest == ModDest::svfCutoff || route.dest == ModDest::svfResonance) && value ("l1_svf_on") == 0.0f)
        return "No effect: the SVF is off";
    if ((route.dest == ModDest::ladderCutoff || route.dest == ModDest::ladderResonance) && value ("l1_ladder_on") == 0.0f)
        return "No effect: the ladder filter is off";
    return {};
}

std::vector<int> routeRows (const synth::RouteTable& routes, int draftSlot, int layer)
{
    std::vector<int> rows;
    if (layer < 0 || layer >= synth::numLayers)
        return rows;
    for (int slot = 0; slot < synth::numRoutes; ++slot)
        if (slot == draftSlot || routes[static_cast<std::size_t> (layer)][static_cast<std::size_t> (slot)].isUsed())
            rows.push_back (slot);
    return rows;
}

const char* routeColumnTitle (RouteColumn c) noexcept
{
    static const char* const titles[] = { "Slot", "Source", "Destination", "Second controller", "Depth",
                                          "Amount", "Note", "" };
    const int i = static_cast<int> (c);
    return i >= 0 && i < static_cast<int> (RouteColumn::count) ? titles[i] : "";
}

Rect routeCell (RouteColumn c) noexcept
{
    switch (c)
    {
        case RouteColumn::slot:        return { 0, 0, 46, routeRowHeight };
        case RouteColumn::source:      return { 50, 3, 180, 24 };
        case RouteColumn::destination: return { 236, 3, 180, 24 };
        case RouteColumn::via:         return { 422, 3, 180, 24 };
        case RouteColumn::depth:       return { 610, 3, 220, 24 };
        case RouteColumn::amount:      return { 840, 0, 150, routeRowHeight };
        case RouteColumn::reason:      return { 996, 0, 262, routeRowHeight };
        case RouteColumn::remove:      return { 1264, 3, 82, 24 };
        case RouteColumn::count:       break;
    }
    return {};
}

int presetRowsPerColumn (int numPresets, int visibleRows) noexcept
{
    const int needed = (numPresets + presetColumns - 1) / presetColumns;
    return needed > visibleRows ? needed : (visibleRows > 0 ? visibleRows : 1);
}

Rect presetCell (int index, int numPresets, int width, int visibleRows) noexcept
{
    const int rows = presetRowsPerColumn (numPresets, visibleRows);
    const int column = index / rows;
    const int left = width * column / presetColumns, right = width * (column + 1) / presetColumns;
    return { left, (index % rows) * presetRowHeight, right - left, presetRowHeight };
}

int presetAt (int x, int y, int numPresets, int width, int visibleRows) noexcept
{
    if (x < 0 || y < 0 || x >= width || width <= 0)
        return -1;
    const int rows = presetRowsPerColumn (numPresets, visibleRows);
    const int row = y / presetRowHeight;
    if (row >= rows)
        return -1;
    for (int column = 0; column < presetColumns; ++column)
        if (x >= width * column / presetColumns && x < width * (column + 1) / presetColumns)
        {
            const int index = column * rows + row;
            return index < numPresets ? index : -1;
        }
    return -1;
}
} // namespace ui
