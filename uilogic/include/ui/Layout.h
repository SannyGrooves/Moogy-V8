#pragma once
// The one-page screen as data, in design units (1400 x 800). No JUCE.
// Signal flow reads left to right, top to bottom: oscillators, mixer, filters; then
// envelopes; then LFOs and voice settings. HOW TO CHANGE the layout: edit Layout.cpp,
// then run the `uilogic` test and look at the screen (see docs/BUILD_AND_TEST.md).
#include "synth/Session.h"

#include <string>
#include <vector>

namespace ui
{
constexpr int mappingRowHeight = 25;
constexpr int designWidth = 1400, designHeight = 800, panelTitleHeight = 20;
constexpr double minScale = 0.75, maxScale = 2.0;

struct Rect
{
    int x = 0, y = 0, w = 0, h = 0;
    int right() const noexcept  { return x + w; }
    int bottom() const noexcept { return y + h; }
    bool overlaps (const Rect& o) const noexcept { return x < o.right() && o.x < right() && y < o.bottom() && o.y < bottom(); }
    bool contains (const Rect& o) const noexcept { return o.x >= x && o.y >= y && o.right() <= right() && o.bottom() <= bottom(); }
};

enum class Widget
{
    knob, segmented, toggle,       // each drives one parameter
    bar,                           // drives one parameter: a level bar to drag sideways
    heading,                       // fixed text
    readout,                       // text that changes
    preview,                       // a static picture of settings
    button,                        // opens something, or an unavailable placeholder
    poolSelector,                  // a session setting, not a parameter
    choice,                        // drives one parameter: a box that opens a list
    number,                        // drives one parameter: a value to drag or type
    waveEditor,                    // draws one oscillator's wave (F11)
    tile,                          // a route target with no knob of its own (amp level, pan)
    chip,                          // a route source, to drag onto a target (F10)
    routeList,                     // the scrolling route rows
    presetList,                    // the scrolling preset names
    nameBox,                       // a box to type in: preset name, search or tags
    tagFilter,                     // the browser's list of tags to filter by
    xyPad,                         // drags two parameters at once (F22)
    wheel,                         // an on-screen pitch or mod wheel
    mappingList,                   // the scrolling MIDI CC mappings
    amountSlider,                  // how far one press of Randomize may turn a control
    bandMeter,                     // the output multiband's gain reduction, band by band
    peakMeter                      // the final output peak (it can pass 0 dBFS)
};

// The header, page bar and status line are on every page.
enum class Page { common, sound, filters, wave, modulation, motion, effects, layers, play, library, output };
constexpr Page allPages[] = { Page::sound, Page::filters, Page::wave, Page::modulation, Page::motion,
                              Page::effects, Page::layers, Page::play, Page::library, Page::output };

struct Panel
{
    std::string title;
    Rect rect;
    Page page = Page::sound;
    bool perLayer = false;                 // shows the layer being edited
};

struct Item
{
    Widget widget = Widget::heading;
    std::string key;                       // unique
    std::string label;
    Rect rect;
    int panel = -1;                        // index into Screen::panels, or -1
    Page page = Page::common;
    int parameter = -1;                    // index into params::table(), or -1
    std::vector<std::string> segments;     // short labels for a segmented control
    bool available = true;
    std::string note;                      // tooltip
    bool followsLayer = false;             // `parameter` is layer 1's; the screen moves it to the layer being edited
    bool secondCopy = false;               // a Filters page copy of a control that has its own place on another page
};

struct Screen
{
    std::vector<Panel> panels;
    std::vector<Item> items;
};

const Screen& screen();
// True if something on page `itemPage` shows while `current` is the open page.
inline bool isShownOn (Page itemPage, Page current) noexcept  { return itemPage == Page::common || itemPage == current; }
int itemIndex (const std::string& key);                // -1 if unknown

// Scales a design rectangle, rounding each edge, so neighbours never come to overlap.
Rect scaled (const Rect&, double scale) noexcept;
// Keeps the scale within 75% to 200% and, if the display size is known (> 0), inside it.
// A display too small for 75% still gets 75%.
double limitScale (double requested, int displayWidth, int displayHeight) noexcept;

// The same control on another layer (0 to 2). `parameter` unchanged if it is global.
int onLayer (int parameter, int layer) noexcept;

// Why a control has no effect with these values; empty when it has one. The screen dims
// such a control and shows this text. The control still works.
std::string inactiveReason (int parameter, const synth::ParameterValues&);

// Whether a route with a depth other than zero takes this pad source, on any layer, as
// its source or its via. The pad does nothing for a source this is false for.
bool padSourceIsUsed (synth::ModSource, const synth::ParameterValues&, const synth::RouteTable&);
// The same as inactiveReason, for the pad's two controls, which need the routes.
std::string padReason (int parameter, const synth::ParameterValues&, const synth::RouteTable&);
} // namespace ui
