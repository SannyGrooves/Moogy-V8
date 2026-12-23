// Phase 2: the parameter list (P01), mappings (P02) and their link to the patch model.
#include "PatchFields.h"
#include "TestHarness.h"
#include "synth/Session.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>

using namespace synth;

namespace
{
    std::string describe (const params::Info& i)
    {
        static const char* const names[] = { "linear", "log", "cubic", "steps" };
        char numbers[96];
        std::snprintf (numbers, sizeof (numbers), "%g|%g|%g", static_cast<double> (i.minimum),
                       static_cast<double> (i.maximum), static_cast<double> (i.defaultValue));
        std::string stored;
        for (const auto& c : i.choices)
            stored += (stored.empty() ? "" : ";") + std::string (c.stored);
        return i.id + "|" + i.name + "|" + names[static_cast<int> (i.mapping)] + "|" + numbers + "|" + stored
               + "|" + std::to_string (i.versionHint);
    }

    // The formulas from the plan, written again here.
    double planValue (const params::Info& i, double n)
    {
        const double lo = i.minimum, hi = i.maximum;
        switch (i.mapping)
        {
            case params::Mapping::linear: return lo + n * (hi - lo);
            case params::Mapping::log:    return lo * std::pow (hi / lo, n);
            case params::Mapping::cubic:  return hi * n * n * n;
            case params::Mapping::steps:  return lo + std::floor (n * (hi - lo) + 0.5);
        }
        return 0.0;
    }
}

TEST_CASE (p01_parameter_list_matches_the_checked_in_list)
{
    std::ifstream file (GOLDEN_PARAMETERS);
    CHECK (file.good());
    std::vector<std::string> wanted;
    for (std::string line; std::getline (file, line);)
        if (! line.empty() && line[0] != '#')
            wanted.push_back (line);

    const auto& table = params::table();
    CHECK (wanted.size() == 821);
    CHECK (table.size() == 821);
    // The Phase 2 and 3 builds had these 141. They must never move or change, except the two
    // limiter parameters, which the owner removed in 1.3 with the limiter (D067). Their IDs
    // are never reused (checked below).
    std::ifstream first (GOLDEN_PARAMETERS_PHASE2);
    CHECK (first.good());
    std::size_t at = 0;
    int retired = 0;
    for (std::string line; std::getline (first, line);)
        if (! line.empty() && line[0] != '#')
        {
            if (line.rfind ("global_limiter_", 0) == 0)
            {
                ++retired;
                continue;
            }
            CHECK (at < table.size() && describe (table[at]) == line);
            ++at;
        }
    CHECK (at == 139 && retired == 2);
    for (const auto& info : table)
        CHECK (std::string (info.id).rfind ("global_limiter_", 0) != 0);
    // The pattern filter and tracking oscillator, removed in 1.3 (D069): never reused either.
    for (const auto& info : table)
        CHECK (info.id.find ("_pattern_") == std::string::npos && info.id.find ("_tracker_") == std::string::npos);
    std::set<std::string> ids;
    int mismatches = 0;
    for (std::size_t i = 0; i < table.size(); ++i)
    {
        ids.insert (table[i].id);
        if (i >= wanted.size() || describe (table[i]) != wanted[i])
        {
            ++mismatches;
            std::printf ("  row %zu: got %s\n", i + 1, describe (table[i]).c_str());
        }
    }
    CHECK (ids.size() == 821);
    CHECK (mismatches == 0);
    std::printf ("  %zu parameters, %zu unique IDs, %d rows differ\n", table.size(), ids.size(), mismatches);
}

TEST_CASE (p02_mappings_match_the_formulas_and_round_trip)
{
    double worstFormula = 0.0, worstTrip = 0.0;
    int formulaMisses = 0;
    for (const auto& i : params::table())
    {
        for (double n : { 0.0, 0.25, 0.5, 0.75, 1.0 })
        {
            const double expected = planValue (i, n);
            const double got = params::fromNormalised (i, static_cast<float> (n));
            const double allowed = std::max (1.0e-5, std::abs (expected) * 1.0e-5);       // 0.001%
            const double error = std::abs (got - expected);
            worstFormula = std::max (worstFormula, error / allowed);
            formulaMisses += error > allowed ? 1 : 0;
        }
        // Value to position and back, within 0.0001 of the range. The values are spread over
        // the plain range, not made from positions, so rounding errors can show.
        for (int k = 0; k <= 1000; ++k)
        {
            float value = i.minimum + static_cast<float> (k / 1000.0) * (i.maximum - i.minimum);
            value = params::limit (i, value);
            const float back = params::fromNormalised (i, params::toNormalised (i, value));
            worstTrip = std::max (worstTrip, std::abs (static_cast<double> (back) - value) / (static_cast<double> (i.maximum) - i.minimum));
        }
    }
    std::printf ("  worst formula error %.3f x the limit; worst round trip %.2e of the range (limit 1e-4)\n",
                 worstFormula, worstTrip);
    CHECK (formulaMisses == 0);
    CHECK (worstTrip <= 1.0e-4);
}

// Found by P17: the host position for 0 dB used to come back as a tiny non-zero level.
TEST_CASE (zero_can_be_reached_exactly_from_a_host_position)
{
    int checked = 0;
    for (const auto& i : params::table())
        if (i.minimum < 0.0f && i.maximum > 0.0f)
        {
            ++checked;
            CHECK (params::fromNormalised (i, params::toNormalised (i, 0.0f)) == 0.0f);
        }
    CHECK (checked > 0);
}

TEST_CASE (limit_rejects_bad_numbers)
{
    for (const auto& i : params::table())
    {
        CHECK (params::limit (i, std::nanf ("")) == i.defaultValue);
        CHECK (params::limit (i, HUGE_VALF) == i.defaultValue);
        CHECK (params::limit (i, -1.0e30f) == i.minimum);
        CHECK (params::limit (i, 1.0e30f) == i.maximum);
    }
}

TEST_CASE (default_values_give_the_default_patch)
{
    Patch built;
    buildPatch (built, params::table(), defaultValues(), AudioSession());
    auto expected = testutil::flatten (Patch());
    for (const auto& [name, value] : testutil::flatten (built))
    {
        const bool same = std::abs (value - expected[name]) < 1.0e-6;
        CHECK (same);
        if (! same) std::printf ("  %s: %g, engine default %g\n", name.c_str(), value, expected[name]);
    }
}

TEST_CASE (each_parameter_changes_only_its_field_and_reads_back)
{
    const auto& table = params::table();
    int wrong = 0;
    for (std::size_t i = 0; i < table.size(); ++i)
    {
        const auto& info = table[i];
        const float other = info.defaultValue == info.maximum ? info.minimum : info.maximum;
        auto values = defaultValues();
        Patch before, after;
        buildPatch (before, table, values, AudioSession());
        values[i] = other;
        buildPatch (after, table, values, AudioSession());
        const auto a = testutil::flatten (before), b = testutil::flatten (after);
        std::vector<std::string> changed;
        for (const auto& [name, value] : a)
            if (b.at (name) != value)
                changed.push_back (name);
        if (changed.size() != 1 || changed[0] != testutil::expectedField (info.id))
        {
            ++wrong;
            std::printf ("  %s changed %zu fields\n", info.id.c_str(), changed.size());
        }
        CHECK (std::abs (params::read (after, info) - other) <= 1.0e-4f * std::max (1.0f, std::abs (other)));
    }
    CHECK (wrong == 0);
}

TEST_CASE (every_limit_agrees_with_the_engine_clamp)
{
    const auto& table = params::table();
    for (bool top : { false, true })
    {
        auto values = defaultValues();
        for (std::size_t i = 0; i < table.size(); ++i)
            values[i] = top ? table[i].maximum : table[i].minimum;
        Patch p;
        buildPatch (p, table, values, AudioSession());
        auto clamped = p;
        clamped.sanitise();
        auto a = testutil::flatten (p), b = testutil::flatten (clamped);
        for (const auto& [name, value] : a)
            if (std::abs (value - b[name]) > 1.0e-6)
            {
                std::printf ("  %s: %g is clamped to %g\n", name.c_str(), value, b[name]);
                CHECK (false);
            }
    }
}

int main() { return testing_::runAll(); }
