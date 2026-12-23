// Phase 2, P16: screen layout, typed values and gesture maths, without JUCE.
#include "TestHarness.h"
#include "ui/Gestures.h"
#include "synth/Effects.h"
#include "ui/Layout.h"
#include "ui/Live.h"
#include "synth/SynthEngine.h"
#include "ui/Previews.h"
#include "ui/RouteText.h"
#include "ui/ValueText.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

using namespace synth;

TEST_CASE (p16_nothing_overlaps_or_leaves_the_window_at_75_100_and_200_percent)
{
    const auto& s = ui::screen();
    // Each page is checked as it is shown: its own items and panels, plus the common items.
    for (const ui::Page page : ui::allPages)
    {
        std::vector<ui::Item> items;
        std::vector<ui::Panel> panels;
        for (const auto& item : s.items)
            if (ui::isShownOn (item.page, page))
                items.push_back (item);
        for (const auto& panel : s.panels)
            if (ui::isShownOn (panel.page, page))
                panels.push_back (panel);
        for (double scale : { 0.75, 1.0, 2.0 })
        {
            const ui::Rect window = ui::scaled ({ 0, 0, ui::designWidth, ui::designHeight }, scale);
            int overlaps = 0, outside = 0, outOfPanel = 0, empty = 0;
            for (std::size_t a = 0; a < items.size(); ++a)
            {
                const auto r = ui::scaled (items[a].rect, scale);
                empty += r.w < 10 || r.h < 10 ? 1 : 0;
                outside += window.contains (r) ? 0 : 1;
                if (items[a].panel >= 0)
                {
                    const auto& own = s.panels[static_cast<std::size_t> (items[a].panel)];
                    CHECK (own.page == items[a].page);
                    auto inner = own.rect;
                    inner.y += ui::panelTitleHeight;
                    inner.h -= ui::panelTitleHeight;
                    if (! ui::scaled (inner, scale).contains (r))
                    {
                        ++outOfPanel;
                        std::printf ("  outside its panel: %s\n", items[a].key.c_str());
                    }
                }
                else
                    for (const auto& panel : panels)
                        if (r.overlaps (ui::scaled (panel.rect, scale)))
                        {
                            ++overlaps;
                            std::printf ("  covers a panel: %s\n", items[a].key.c_str());
                        }
                for (std::size_t b = a + 1; b < items.size(); ++b)
                    if (r.overlaps (ui::scaled (items[b].rect, scale)))
                    {
                        ++overlaps;
                        std::printf ("  overlap: %s and %s\n", items[a].key.c_str(), items[b].key.c_str());
                    }
            }
            for (std::size_t a = 0; a < panels.size(); ++a)
            {
                outside += window.contains (ui::scaled (panels[a].rect, scale)) ? 0 : 1;
                for (std::size_t b = a + 1; b < panels.size(); ++b)
                    overlaps += ui::scaled (panels[a].rect, scale).overlaps (ui::scaled (panels[b].rect, scale)) ? 1 : 0;
            }
            std::printf ("  page %d at %3.0f%%: %zu items, %zu panels; %d overlaps, %d outside the window, %d outside a panel\n",
                         static_cast<int> (page), scale * 100.0, items.size(), panels.size(), overlaps, outside, outOfPanel);
            CHECK (overlaps == 0);
            CHECK (outside == 0);
            CHECK (outOfPanel == 0);
            CHECK (empty == 0);
        }
    }
}

TEST_CASE (q14_route_cells_fit_their_row_and_preset_cells_do_not_overlap)
{
    int overlaps = 0, outside = 0;
    const ui::Rect row { 0, 0, 1368 - 14, ui::routeRowHeight };      // leaves room for a scroll bar
    for (int a = 0; a < static_cast<int> (ui::RouteColumn::count); ++a)
    {
        const auto r = ui::routeCell (static_cast<ui::RouteColumn> (a));
        outside += row.contains (r) ? 0 : 1;
        for (int b = a + 1; b < static_cast<int> (ui::RouteColumn::count); ++b)
            overlaps += r.overlaps (ui::routeCell (static_cast<ui::RouteColumn> (b))) ? 1 : 0;
    }
    CHECK (overlaps == 0);
    CHECK (outside == 0);
    int wrong = 0;
    for (int n : { 0, 1, 4, 5, 91, 92, 93, 500, 2000 })
    {
        const int width = 1350, visible = 23;
        for (int i = 0; i < n; ++i)
        {
            const auto r = ui::presetCell (i, n, width, visible);
            wrong += r.x >= 0 && r.x + r.w <= width ? 0 : 1;
            wrong += ui::presetAt (r.x + 1, r.y + 1, n, width, visible) == i ? 0 : 1;
            wrong += ui::presetAt (r.x + r.w - 1, r.y + r.h - 1, n, width, visible) == i ? 0 : 1;
            if (i > 0)
                wrong += r.overlaps (ui::presetCell (i - 1, n, width, visible)) ? 1 : 0;
        }
        wrong += ui::presetAt (-1, 0, n, width, visible) == -1 ? 0 : 1;
        wrong += ui::presetAt (width, 0, n, width, visible) == -1 ? 0 : 1;
        if (n == 0)
            wrong += ui::presetAt (1, 1, n, width, visible) == -1 ? 0 : 1;
    }
    CHECK (wrong == 0);
}

TEST_CASE (q14_route_amounts_and_reasons)
{
    const auto text = [] (ModSource source, ModDest dest, float depth)
    {
        return ui::routeAmountText ({ source, dest, ModSource::none }, depth);
    };
    CHECK (text (ModSource::envelope1, ModDest::osc1Pitch, 50.0f) == "up to +12.00 st");
    CHECK (text (ModSource::lfo1, ModDest::ladderCutoff, -50.0f) == "\xc2\xb1" "2.50 oct");
    CHECK (text (ModSource::velocity, ModDest::osc2Width, 100.0f) == "up to +45.0 points");
    CHECK (text (ModSource::modWheel, ModDest::osc1Level, -25.0f) == "up to -25.0 points");
    CHECK (text (ModSource::envelope3, ModDest::ampLevel, -100.0f) == "up to -100.0% gain");
    CHECK (text (ModSource::key, ModDest::lfo2Rate, 10.0f) == "\xc2\xb1" "0.50 oct");
    CHECK (text (ModSource::none, ModDest::pan, 10.0f).empty());
    // Every pair of listed names is different, so a menu never shows two the same.
    std::set<std::string> sources, destinations;
    for (int i = 0; i < numModSources; ++i)
        sources.insert (ui::sourceLabel (static_cast<ModSource> (i)));
    for (int i = 0; i < numModDests; ++i)
        destinations.insert (ui::destinationLabel (static_cast<ModDest> (i)));
    CHECK (static_cast<int> (sources.size()) == numModSources);
    CHECK (static_cast<int> (destinations.size()) == numModDests);

    ParameterValues values = defaultValues();
    const auto set = [&values] (const char* id, float v) { values[static_cast<std::size_t> (params::indexOf (id))] = v; };
    const auto reason = [&values] (ModDest dest, float depth)
    {
        return ui::routeReason ({ ModSource::lfo1, dest, ModSource::none }, depth, values);
    };
    set ("l1_osc2_wave", 1.0f);                                     // sawtooth
    set ("l1_svf_on", 0.0f);
    set ("l1_ladder_on", 1.0f);
    CHECK (reason (ModDest::pan, 0.0f) == "No effect: depth is 0%");
    CHECK (reason (ModDest::pan, 1.0f).empty());
    CHECK (reason (ModDest::osc2Shape, 1.0f) == "No effect: oscillator 2 is not a triangle");
    CHECK (reason (ModDest::osc2Width, 1.0f) == "No effect: oscillator 2 is not a pulse");
    CHECK (reason (ModDest::svfCutoff, 1.0f) == "No effect: the SVF is off");
    CHECK (reason (ModDest::ladderResonance, 1.0f).empty());
    set ("l1_osc2_wave", 2.0f);                                     // pulse
    CHECK (reason (ModDest::osc2Width, 1.0f).empty());
    set ("l1_ladder_on", 0.0f);
    CHECK (reason (ModDest::ladderCutoff, 1.0f) == "No effect: the ladder filter is off");

    RouteTable table {};
    table[0][5] = { ModSource::lfo1, ModDest::pan, ModSource::none };
    table[0][63] = table[0][5];
    CHECK (ui::routeRows (table, -1) == (std::vector<int> { 5, 63 }));
    CHECK (ui::routeRows (table, 0) == (std::vector<int> { 0, 5, 63 }));
}

TEST_CASE (p16_every_parameter_except_route_depths_has_exactly_one_control)
{
    const auto& table = params::table();
    std::vector<int> controls (table.size(), 0);
    std::vector<ui::Item> copies;                        // the Filters page's second copies
    std::set<std::string> keys;
    std::set<std::string> onlyOnFilters;                 // controls whose one place is the Filters page
    for (const auto& item : ui::screen().items)
    {
        CHECK (keys.insert (item.key).second);
        const bool drives = item.widget == ui::Widget::knob || item.widget == ui::Widget::segmented || item.widget == ui::Widget::toggle
                            || item.widget == ui::Widget::choice || item.widget == ui::Widget::number
                            || item.widget == ui::Widget::bar;
        CHECK (drives == (item.parameter >= 0));
        if (item.parameter < 0)
            continue;
        const auto& info = table[static_cast<std::size_t> (item.parameter)];
        CHECK (item.key == (item.secondCopy ? "quick." + info.id : info.id));
        if (item.secondCopy)
        {
            CHECK (item.page == ui::Page::filters);
            copies.push_back (item);
            continue;
        }
        if (item.page == ui::Page::filters)               // all else there is a copy
            onlyOnFilters.insert (info.id);
        // A control that follows the layer being edited stands for that control on each layer.
        if (item.followsLayer)
        {
            CHECK (info.layer == 0);
            for (int layer = 0; layer < numLayers; ++layer)
            {
                const int there = ui::onLayer (item.parameter, layer);
                const auto& copy = table[static_cast<std::size_t> (there)];
                CHECK (copy.layer == layer && copy.field == info.field && copy.index == info.index
                       && copy.choices.size() == info.choices.size() && copy.id.substr (2) == info.id.substr (2));
                ++controls[static_cast<std::size_t> (there)];
            }
        }
        else
            ++controls[static_cast<std::size_t> (item.parameter)];
        if (item.widget == ui::Widget::segmented)
            CHECK (item.segments.size() == info.choices.size());
        if (item.widget == ui::Widget::toggle)
            CHECK (info.choices.size() == 2);
    }
    int with = 0, wrong = 0;
    for (std::size_t i = 0; i < table.size(); ++i)
    {
        const int expected = table[i].field == params::Field::routeDepth ? 0 : 1;
        wrong += controls[i] == expected ? 0 : 1;
        with += controls[i];
        if (controls[i] != expected)
            std::printf ("  %s has %d controls\n", table[i].id.c_str(), controls[i]);
    }
    std::printf ("  %d parameter controls\n", with);
    CHECK (wrong == 0);
    CHECK ((onlyOnFilters == std::set<std::string> { "l1_tube_type", "l1_tube_saturation", "l1_tube_warmth",
                                                     "l1_tube_colour" }));
    int depths = 0;
    for (const auto& info : table)
        depths += info.field == params::Field::routeDepth ? 1 : 0;
    CHECK (depths == numLayers * numRoutes);
    CHECK (with == params::count - depths);

    // G02 (docs/FILTERS_PAGE_PLAN.md): exactly the listed second copies, each like its original.
    const std::set<std::string> listed {
        "l1_osc1_level", "l1_osc2_level", "l1_osc3_level", "l1_noise_level", "l1_mix_drive",
        "l1_svf_on", "l1_svf_mode", "l1_ladder_on", "l1_filter_routing",
        "l1_svf_cutoff", "l1_svf_res", "l1_ladder_cutoff", "l1_ladder_res",
        "l1_svf_env2", "l1_ladder_env2", "l1_svf_keytrack", "l1_ladder_keytrack",
        "l1_svf_fm", "l1_ladder_fm", "l1_filter_fm_from",
        "l1_env2_delay", "l1_env2_attack", "l1_env2_hold", "l1_env2_decay", "l1_env2_sustain", "l1_env2_release",
        "l1_env1_delay", "l1_env1_attack", "l1_env1_hold", "l1_env1_decay", "l1_env1_sustain", "l1_env1_release",
        "l1_fxlp_on", "l1_fxlp_cutoff", "l1_fxlp_res", "l1_delay_lowcut", "l1_delay_highcut", "l1_delay2_lowcut",
        "l1_delay2_highcut", "l1_delay_on", "l1_delay2_on",        // the delays' on switches (crashreport F2)
        "global_reverb_on", "global_reverb_type", "global_reverb_decay", "global_reverb_mix" };
    CHECK (listed.size() == 45);
    std::set<std::string> found;
    int unlike = 0;
    for (const auto& copy : copies)
    {
        const auto& info = table[static_cast<std::size_t> (copy.parameter)];
        CHECK (found.insert (info.id).second);
        const int original = ui::itemIndex (info.id);
        CHECK (original >= 0);
        const auto& first = ui::screen().items[static_cast<std::size_t> (original)];
        unlike += first.parameter == copy.parameter && first.widget == copy.widget && first.segments == copy.segments
                          && first.followsLayer == (info.layer == 0) && copy.followsLayer == (info.layer == 0) ? 0 : 1;
    }
    std::printf ("  %zu second copies on the Filters page; %d unlike their original\n", copies.size(), unlike);
    CHECK (found == listed);
    CHECK (unlike == 0);
}

namespace
{
    float typed (const char* id, const char* text, float current, bool& ok)
    {
        const int i = params::indexOf (id);
        float out = -12345.0f;
        ok = ui::parseValue (params::table()[static_cast<std::size_t> (i)], text, current, out);
        return out;
    }
}

TEST_CASE (tu15_the_tube_picture_is_what_the_engine_does_to_the_tone)
{
    // The engine's own voice-rate chain, with only the tube on, given the same tone.
    const int period = static_cast<int> (ui::tubePreviewRate / ui::tubePreviewHz);
    CHECK (period == 400);
    double worst = 0.0;
    int unchanged = 0;
    for (int type = 0; type <= numTubeVoicings; ++type)
    {
        EffectSettings e;
        e.tubeType = type;
        e.tubeSaturation = 1.4f;
        e.tubeWarmth = 0.3f;
        e.tubeColour = 0.25f;
        const auto cycle = ui::tubePreview (e, period);
        CHECK (static_cast<int> (cycle.in.size()) == period && static_cast<int> (cycle.out.size()) == period);
        VoiceRateEffects chain;
        chain.prepare (ui::tubePreviewRate);
        chain.apply (e, true);
        for (int n = 0; n < 41 * period; ++n)
        {
            const double x = ui::tubePreviewPeak * std::sin (2.0 * pi * (n % period) / period);
            float left = static_cast<float> (x), right = left;
            if (chain.isActive())
                chain.process (left, right);
            if (n >= 40 * period)
                worst = std::max (worst, std::abs (static_cast<double> (left - cycle.out[static_cast<std::size_t> (n - 40 * period)])));
        }
        unchanged += cycle.in == cycle.out ? 1 : 0;
        if (type == 0)
            CHECK (cycle.in == cycle.out);
    }
    std::printf ("  21 settings: picture against the engine, largest difference %.2g; %d with the tone unchanged\n", worst, unchanged);
    CHECK (worst < 1.0e-5);
    CHECK (unchanged == 1);                      // only Off
}

TEST_CASE (p16_typed_values)
{
    struct Good { const char* id; const char* text; float current; float expected; };
    const Good good[] = {
        { "l1_svf_cutoff", "440", 100.0f, 440.0f },          // bare: the shown unit is Hz
        { "l1_svf_cutoff", "2", 5000.0f, 2000.0f },          // bare: the shown unit is kHz
        { "l1_svf_cutoff", "2.5 kHz", 100.0f, 2500.0f },
        { "l1_svf_cutoff", "2,5khz", 100.0f, 2500.0f },      // comma as the decimal mark
        { "l1_svf_cutoff", " 1.5 K ", 100.0f, 1500.0f },
        { "l1_svf_cutoff", "300HZ", 5000.0f, 300.0f },
        { "l1_svf_cutoff", "99999", 100.0f, 20000.0f },      // limited
        { "l1_svf_cutoff", "-3", 100.0f, 20.0f },
        { "l1_env1_attack", "250", 0.005f, 0.25f },          // shown in ms
        { "l1_env1_attack", "2", 3.0f, 2.0f },               // shown in s
        { "l1_env1_attack", "2 s", 0.005f, 2.0f },
        { "l1_env1_attack", "15ms", 3.0f, 0.015f },
        { "l1_env1_delay", "0", 1.0f, 0.0f },
        { "l1_osc1_level", "55", 0.0f, 55.0f },
        { "l1_osc1_level", "55 %", 0.0f, 55.0f },
        { "l1_osc1_level", "150%", 0.0f, 100.0f },
        { "l1_svf_env2", "-40", 0.0f, -40.0f },
        { "l1_osc1_freq", "+3.5 st", 0.0f, 3.5f },
        { "l1_osc1_freq", "-12", 0.0f, -7.0f },
        { "l1_detune", "12 cents", 0.0f, 12.0f },
        { "l1_detune", "12,5 ct", 0.0f, 12.5f },
        { "global_output_level", "-6 dB", 0.0f, -6.0f },
        { "global_output_level", "off", 0.0f, -60.0f },
        { "global_output_level", "Off", 0.0f, -60.0f },
        { "global_output_level", "20", 0.0f, 6.0f },
        { "global_mb_release", "250 ms", 0.5f, 0.25f },
        { "global_mb_release", "0.2 s", 0.5f, 0.2f },
        { "global_mb_ratio", "10", 21.0f, 10.0f },
        { "l1_unison", "4", 1.0f, 4.0f },
        { "l1_unison", "3.6", 1.0f, 4.0f },                  // whole numbers are rounded
        { "global_bend_range", "12 st", 2.0f, 12.0f },
        { "l1_lfo1_division", "1/8", 5.0f, 6.0f },
        { "l1_lfo1_division", "1/8 Dotted", 5.0f, 12.0f },
        { "l1_osc1_wave", "pulse", 1.0f, 2.0f },
    };
    int failed = 0;
    for (const auto& g : good)
    {
        bool ok = false;
        const float got = typed (g.id, g.text, g.current, ok);
        if (! ok || std::abs (got - g.expected) > 1.0e-4f * std::max (1.0f, std::abs (g.expected)))
        {
            ++failed;
            std::printf ("  %s \"%s\": ok %d, got %g, wanted %g\n", g.id, g.text, ok, got, g.expected);
        }
    }
    CHECK (failed == 0);

    const char* const unreadable[][2] = {
        { "l1_svf_cutoff", "" }, { "l1_svf_cutoff", "abc" }, { "l1_svf_cutoff", "12 apples" },
        { "l1_svf_cutoff", "5 s" }, { "l1_svf_cutoff", "1.2.3" }, { "l1_svf_cutoff", "nan" },
        { "l1_svf_cutoff", "inf" }, { "l1_svf_cutoff", "1e3" }, { "l1_svf_cutoff", "k" },
        { "l1_env1_attack", "3 Hz" }, { "l1_osc1_level", "5 dB" }, { "l1_osc1_freq", "--2" },
        { "l1_unison", "4 voices" }, { "l1_lfo1_division", "1/3" }, { "global_output_level", "loud" },
    };
    for (const auto& u : unreadable)
    {
        bool ok = true;
        const float got = typed (u[0], u[1], 100.0f, ok);
        CHECK (! ok);
        CHECK (got == -12345.0f);                            // the value is left alone
        if (ok) std::printf ("  accepted \"%s\" for %s\n", u[1], u[0]);
    }
    bool ok = true;
    typed ("l1_svf_cutoff", std::string (500, '9').c_str(), 100.0f, ok);
    CHECK (! ok);
}

TEST_CASE (p16_every_shown_value_can_be_typed_back)
{
    int failed = 0;
    long checked = 0;
    for (const auto& info : params::table())
        for (int k = 0; k <= 500; ++k, ++checked)
        {
            const float value = params::fromNormalised (info, static_cast<float> (k / 500.0));
            const std::string shown = ui::formatValue (info, value);
            float back = 0.0f;
            const bool ok = ui::parseValue (info, shown, value, back);
            // Reading the shown text must show the same text again.
            if (! ok || ui::formatValue (info, back) != shown)
            {
                if (++failed <= 5)
                    std::printf ("  %s: %g shown \"%s\" -> %d %g\n", info.id.c_str(), value, shown.c_str(), ok, back);
            }
        }
    std::printf ("  %ld values, %d did not come back\n", checked, failed);
    CHECK (failed == 0);
}

TEST_CASE (p16_gesture_maths)
{
    CHECK (std::abs (ui::dragBy (0.0, -200.0, false) - 1.0) < 1e-12);     // 200 pixels up
    CHECK (std::abs (ui::dragBy (0.5, 100.0, false) - 0.0) < 1e-12);
    CHECK (std::abs (ui::dragBy (0.5, -20.0, true) - 0.51) < 1e-12);      // 10 times finer
    CHECK (ui::dragBy (0.9, -500.0, false) == 1.0);
    CHECK (ui::dragBy (0.1, 500.0, false) == 0.0);
    const auto& table = params::table();
    const auto& level = table[static_cast<std::size_t> (params::indexOf ("l1_osc1_level"))];
    const auto& wave = table[static_cast<std::size_t> (params::indexOf ("l1_osc1_wave"))];
    const auto& unison = table[static_cast<std::size_t> (params::indexOf ("l1_unison"))];
    CHECK (std::abs (ui::stepBy (level, 0.5, 1, false) - 0.51) < 1e-12);
    CHECK (std::abs (ui::stepBy (level, 0.5, -1, true) - 0.499) < 1e-12);
    CHECK (ui::stepBy (wave, 0.0, 1, false) == 0.5);
    CHECK (ui::stepBy (wave, 0.5, 1, true) == 1.0);                      // Shift does not split steps
    CHECK (ui::stepBy (wave, 1.0, 1, false) == 1.0);
    CHECK (std::abs (ui::stepBy (unison, 0.0, 1, false) - 1.0 / 7.0) < 1e-12);

    ui::WheelSteps wheel;
    CHECK (wheel.add (0.47, false) == 1);
    CHECK (wheel.add (-0.47, false) == -1);
    CHECK (wheel.add (0.0, false) == 0);
    int steps = 0;
    for (int i = 0; i < 26; ++i)
        steps += wheel.add (0.01, true);                                 // trackpad: 0.26 of travel
    CHECK (steps == 2);
    CHECK (wheel.add (-0.101, true) == -1);                              // a new direction starts afresh
}

TEST_CASE (screen_size_is_limited_to_75_to_200_percent_and_the_display)
{
    CHECK (ui::limitScale (1.0, 0, 0) == 1.0);
    CHECK (ui::limitScale (0.1, 0, 0) == 0.75);
    CHECK (ui::limitScale (9.0, 0, 0) == 2.0);
    CHECK (std::abs (ui::limitScale (2.0, 1920, 1080) - 1.35) < 1e-12);
    CHECK (ui::limitScale (1.0, 800, 600) == 0.75);
    CHECK (ui::limitScale (std::nan (""), 0, 0) == 1.0);
}

TEST_CASE (controls_with_no_effect_say_why)
{
    auto v = defaultValues();
    const auto why = [&v] (const char* id) { return ui::inactiveReason (params::indexOf (id), v); };
    const auto set = [&v] (const char* id, float value) { v[static_cast<std::size_t> (params::indexOf (id))] = value; };
    CHECK (! why ("l1_osc2_shape").empty());
    CHECK (! why ("l1_osc2_width").empty());
    set ("l1_osc2_wave", 0.0f);
    CHECK (why ("l1_osc2_shape").empty());
    CHECK (! why ("l1_osc1_shape").empty());                   // only oscillator 2 changed
    set ("l1_osc3_wave", 2.0f);
    CHECK (why ("l1_osc3_width").empty());
    CHECK (why ("l1_svf_cutoff").empty());
    set ("l1_svf_on", 0.0f);
    for (const char* id : { "l1_svf_cutoff", "l1_svf_res", "l1_svf_keytrack", "l1_svf_env2", "l1_svf_mode", "l1_filter_routing" })
        CHECK (! why (id).empty());
    CHECK (why ("l1_ladder_cutoff").empty());
    CHECK (why ("l1_lfo2_rate").empty());
    CHECK (! why ("l1_lfo2_division").empty());
    set ("l1_lfo2_sync", 1.0f);
    CHECK (! why ("l1_lfo2_rate").empty());
    CHECK (why ("l1_lfo2_division").empty());
    CHECK (why ("l1_lfo1_rate").empty());
    CHECK (! why ("l1_detune").empty());
    set ("l1_unison", 2.0f);
    CHECK (why ("l1_detune").empty());
    CHECK (why ("l1_noise_level").empty());
}

TEST_CASE (new_controls_with_no_effect_say_why_on_their_own_layer)
{
    auto v = defaultValues();
    const auto why = [&v] (const char* id) { return ui::inactiveReason (params::indexOf (id), v); };
    const auto set = [&v] (const char* id, float value) { v[static_cast<std::size_t> (params::indexOf (id))] = value; };
    for (const char* id : { "l1_osc1_position", "l1_osc1_fm", "l1_svf_fm", "l1_sat_drive", "l1_fxlp_cutoff", "l1_ring_mix",
                            "l1_phaser_rate", "l1_delay_mix", "l1_delay_lowcut", "l1_delay2_mix", "l1_delay2_duck", "l1_chorus_depth",
                            "l1_arp_mode", "l1_arp_step01", "global_reverb_mix", "global_seq_rate",
                            "global_seq_step01_gate" })
        CHECK (! why (id).empty());
    // Switching layer 2's effect on does nothing to layer 1's.
    set ("l2_delay_on", 1.0f);
    CHECK (why ("l2_delay_mix").empty() && ! why ("l1_delay_mix").empty() && ! why ("l3_delay_mix").empty());
    set ("l3_lfo1_sync", 1.0f);
    CHECK (! why ("l3_lfo1_rate").empty() && why ("l1_lfo1_rate").empty());
    set ("l2_delay_sync", 1.0f);
    CHECK (! why ("l2_delay_time").empty() && why ("l2_delay_division").empty());
    set ("l1_osc1_type", 1.0f);
    CHECK (! why ("l1_osc1_wave").empty() && ! why ("l1_osc1_position").empty() && why ("l2_osc1_wave").empty());
    set ("l1_osc1_type", 2.0f);
    CHECK (why ("l1_osc1_position").empty());
    set ("l1_osc1_fm_from", 1.0f);
    set ("l1_filter_fm_from", 2.0f);
    CHECK (why ("l1_osc1_fm").empty() && why ("l1_svf_fm").empty());
    set ("l1_arp_on", 1.0f);
    set ("l1_arp_length", 4.0f);
    CHECK (why ("l1_arp_step04").empty() && ! why ("l1_arp_step05").empty());
    set ("global_seq_on", 1.0f);
    set ("global_seq_steps", 8.0f);
    CHECK (why ("global_seq_step08_gate").empty() && ! why ("global_seq_step09_gate").empty());
    set ("global_reverb_on", 1.0f);
    CHECK (why ("global_reverb_mix").empty());
}

// F10 and Phase 4: with no routes, the engine's value of every destination must sit where
// the knob it is marked on sits. This checks the units of livePosition against the engine.
TEST_CASE (live_values_map_back_onto_the_knobs_they_move)
{
    const auto& table = params::table();
    int knobs = 0, wrong = 0;
    std::vector<bool> reached (numModDests, false);
    for (int trial = 0; trial < 6; ++trial)
        for (int layer = 0; layer < numLayers; ++layer)
        {
            auto v = defaultValues();
            const auto set = [&v] (const std::string& id, float value)
            { v[static_cast<std::size_t> (params::indexOf (id))] = value; };
            // Every destination control at its own place on its travel.
            for (std::size_t i = 0; i < table.size(); ++i)
                if (ui::destinationOf (static_cast<int> (i)) != ModDest::none)
                    v[i] = params::fromNormalised (table[i], 0.15f + 0.7f * static_cast<float> ((i * 7 + static_cast<std::size_t> (trial) * 3) % 11) / 10.0f);
            const std::string at = "l" + std::to_string (layer + 1) + "_";
            set (at + "on", 1.0f);
            set (at + "env1_sustain", 80.0f);
            // The cutoff in use also follows the key and envelope 2.
            for (const char* id : { "svf_keytrack", "svf_env2", "ladder_keytrack", "ladder_env2" })
                set (at + id, 0.0f);
            for (int l = 0; l < numLfos; ++l)
                set (at + "lfo" + std::to_string (l + 1) + "_sync", 0.0f);

            auto engine = std::make_unique<SynthEngine>();
            engine->prepare (48000.0, {});
            auto patch = std::make_unique<Patch>();
            buildPatch (*patch, table, v, AudioSession {});
            engine->setPatch (*patch);
            engine->noteOn (60, 100);
            std::vector<float> left (4800), right (4800);
            engine->render (left.data(), right.data(), 4800);
            DisplaySnapshot picture;
            engine->describe (layer, picture);
            CHECK (picture.voice);
            for (std::size_t i = 0; i < table.size(); ++i)
            {
                const auto dest = ui::destinationOf (static_cast<int> (i));
                if (dest == ModDest::none || table[i].layer != layer)
                    continue;
                ++knobs;
                reached[static_cast<std::size_t> (dest)] = true;
                const float where = ui::livePosition (static_cast<int> (i), picture.destination[static_cast<std::size_t> (dest)]);
                const float knob = params::toNormalised (table[i], v[i]);
                if (! (std::abs (where - knob) <= ui::markThreshold))
                {
                    ++wrong;
                    std::printf ("  %s: knob at %.4f, mark at %.4f\n", table[i].id.c_str(), knob, where);
                }
            }
            CHECK (std::abs (picture.destination[static_cast<std::size_t> (ModDest::ampLevel)] - 1.0f) < 1.0e-6f);
        }
    std::printf ("  %d knobs compared, %d out of place\n", knobs, wrong);
    CHECK (wrong == 0);
    int missing = 0;
    for (int d = 1; d < numModDests; ++d)
        if (! reached[static_cast<std::size_t> (d)] && d != static_cast<int> (ModDest::ampLevel) && d != static_cast<int> (ModDest::pan))
            ++missing;
    CHECK (missing == 0);              // every destination but the two tiles has a knob
    CHECK (ui::ampText (1.5f) == "150%" && ui::panText (0.0f) == "centre" && ui::panText (-0.3f) == "30% left"
           && ui::panText (1.0f) == "100% right");
}

TEST_CASE (preview_graphs_follow_the_settings)
{
    LayerSettings layer;
    layer.svf.cutoffHz = layer.ladder.cutoffHz = 1000.0f;
    constexpr int points = 301;                                // 100 points per decade
    const auto at1k = static_cast<std::size_t> (std::lround (std::log10 (1000.0 / 20.0) * 100.0));
    const auto svf = ui::filterPreview (layer, 0, points), ladder = ui::filterPreview (layer, 1, points);
    CHECK (std::abs (svf[at1k] - (-6.02)) < 0.15);             // Q 0.5 at the cutoff
    CHECK (std::abs (ladder[at1k] - (-12.04)) < 0.25);         // four poles, 3 dB each
    CHECK (std::abs (svf[0]) < 0.1);
    layer.ladder.on = false;
    for (float db : ui::filterPreview (layer, 1, points))
        CHECK (db == 0.0f);

    OscillatorSettings osc;
    osc.wave = Waveform::pulse;
    osc.width = 0.25f;
    const auto pulse = ui::oscillatorPreview (osc, 401);
    CHECK (std::count (pulse.begin(), pulse.end(), 1.0f) == 101 || std::count (pulse.begin(), pulse.end(), 1.0f) == 100);
    for (auto wave : { Waveform::saw, Waveform::triangle, Waveform::pulse })
    {
        osc.wave = wave;
        for (float y : ui::oscillatorPreview (osc, 97))
            CHECK (y >= -1.0f && y <= 1.0f);
    }
    EnvelopeSettings env;
    env.sustain = 0.5f;
    const auto shape = ui::envelopePreview (env, 200);
    CHECK (shape.size() == 200);
    CHECK (shape.front() == 0.0f);
    CHECK (*std::max_element (shape.begin(), shape.end()) > 0.95f);
    CHECK (shape.back() < 0.01f);
    for (int w = 0; w < numLfoWaves; ++w)
        for (float y : ui::lfoPreview (static_cast<LfoWave> (w), 120))
            CHECK (y >= -1.0f && y <= 1.0f);
}

int main() { return testing_::runAll(); }
