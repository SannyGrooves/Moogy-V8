// Phase 25, RZ01 to RZ07 of docs/PHASE_25_PLAN.md: the preset randomizer, without JUCE.
// RZ06 checks only level and shape. It cannot tell whether a result sounds good.
#include "ReleasePhrase.h"
#include "TestHarness.h"

#include "synth/Parameters.h"
#include "ui/Layout.h"
#include "ui/Randomizer.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace testutil;
using namespace synth;

namespace
{
    struct Start
    {
        std::string name;
        bool bass = false;
        ParameterValues values {};
        RouteTable routes {};
    };

    std::vector<Start> factorySounds()
    {
        std::vector<Start> out;
        for (const auto* recipes : { &factory::starters(), &factory::sounds() })
            for (const auto& r : *recipes)
            {
                const auto built = factory::build (r);
                out.push_back ({ r.name, r.kind == factory::Kind::bass, built.values, built.routes });
            }
        return out;
    }

    // Every setting anywhere in its range, with a few routes on each layer.
    Start randomSound (unsigned seed)
    {
        std::mt19937 chance (seed);
        const auto unit = [&] { return static_cast<float> (static_cast<double> (chance()) / 4294967295.0); };
        Start s;
        s.name = "random " + std::to_string (seed);
        const auto& table = params::table();
        for (std::size_t i = 0; i < table.size(); ++i)
            s.values[i] = params::limit (table[i], params::fromNormalised (table[i], unit()));
        for (int l = 0; l < numLayers; ++l)
        {
            // Mostly heard, so that the layer's controls are there to be turned.
            const auto set = [&] (const char* name, float v)
            {
                s.values[static_cast<std::size_t> (params::indexOf ("l" + std::to_string (l + 1) + "_" + name))] = v;
            };
            set ("on", unit() < 0.9f ? 1.0f : 0.0f);
            set ("mute", unit() < 0.1f ? 1.0f : 0.0f);
            set ("solo", unit() < 0.05f ? 1.0f : 0.0f);
            for (int r = 0; r < 12; ++r)
                s.routes[static_cast<std::size_t> (l)][static_cast<std::size_t> (r)] =
                    { static_cast<ModSource> (chance() % numModSources), static_cast<ModDest> (chance() % numModDests),
                      ModSource::none };
        }
        return s;
    }

    // Section 3 of the plan, written out again here by ID so that the test does not
    // depend on the code it checks. "#" stands for a number.
    bool listedInThePlan (const std::string& id)
    {
        static const std::set<std::string> allowed {
            "l#_osc#_shape", "l#_osc#_width", "l#_osc#_position", "l#_osc#_fm", "l#_mix_drive",
            "l#_svf_cutoff", "l#_ladder_cutoff", "l#_svf_res", "l#_ladder_res", "l#_svf_keytrack", "l#_ladder_keytrack",
            "l#_svf_env#", "l#_ladder_env#", "l#_svf_fm", "l#_ladder_fm",
            "l#_env#_hold", "l#_env#_attack", "l#_env#_decay", "l#_env#_sustain", "l#_env#_release",
            "l#_lfo#_rate", "l#_lfo#_variation", "l#_detune", "l#_route#_depth",
            "l#_sat_drive", "l#_sat_mix", "l#_fxlp_cutoff", "l#_fxlp_res", "l#_ring_freq", "l#_ring_mix",
            "l#_phaser_rate", "l#_phaser_depth", "l#_phaser_feedback", "l#_phaser_mix",
            "l#_delay_time", "l#_delay_feedback", "l#_delay_mix", "l#_delay#_time", "l#_delay#_feedback", "l#_delay#_mix",
            "l#_delay#_mod_depth", "l#_chorus_rate", "l#_chorus_depth", "l#_chorus_feedback", "l#_chorus_mix",
            "l#_tube_saturation", "l#_tube_warmth", "l#_tube_colour", "global_reverb_decay", "global_reverb_mix" };
        std::string shape;
        for (std::size_t i = 0; i < id.size(); ++i)
        {
            if (id[i] >= '0' && id[i] <= '9')
            {
                if (shape.empty() || shape.back() != '#')
                    shape += '#';
            }
            else
                shape += id[i];
        }
        return allowed.count (shape) != 0;
    }

    struct Tally
    {
        long presses = 0, changed = 0, tooFar = 0, unlisted = 0, projectOnly = 0, stepped = 0, noEffect = 0, unheard = 0,
             loudness = 0, pitch = 0, badRoute = 0, outOfRange = 0;
        double furthestShare = 0.0;                   // the largest move, as a share of the amount
        std::set<int> fieldsTurned;
    };

    void check (const Start& s, double amount, std::uint32_t seed, Tally& t)
    {
        const auto changes = ui::randomize (s.values, s.routes, amount, seed);
        ++t.presses;
        const auto value = [&] (int layer, const char* name)
        {
            return s.values[static_cast<std::size_t> (params::indexOf ("l" + std::to_string (layer + 1) + "_" + name))];
        };
        bool anySolo = false;
        for (int l = 0; l < numLayers; ++l)
            anySolo = anySolo || (value (l, "on") > 0.5f && value (l, "solo") > 0.5f);
        std::set<int> seen;
        for (const auto& [index, next] : changes)
        {
            const auto& info = params::table()[static_cast<std::size_t> (index)];
            CHECK (seen.insert (index).second);
            const float before = s.values[static_cast<std::size_t> (index)];
            const double moved = std::abs (static_cast<double> (params::toNormalised (info, next))
                                           - static_cast<double> (params::toNormalised (info, before)));
            ++t.changed;
            t.fieldsTurned.insert (static_cast<int> (info.field));
            t.furthestShare = std::max (t.furthestShare, moved / ui::limitRandomAmount (amount));
            t.tooFar += moved <= ui::limitRandomAmount (amount) ? 0 : 1;
            t.outOfRange += std::isfinite (next) && params::limit (info, next) == next ? 0 : 1;
            t.unlisted += listedInThePlan (info.id) ? 0 : 1;
            t.projectOnly += params::isInPreset (info) ? 0 : 1;
            t.stepped += info.isStepped() ? 1 : 0;
            t.noEffect += ui::inactiveReason (index, s.values).empty() ? 0 : 1;
            if (info.layer >= 0)
                t.unheard += value (info.layer, "on") < 0.5f || value (info.layer, "mute") > 0.5f
                                     || (anySolo && value (info.layer, "solo") < 0.5f) ? 1 : 0;
            const auto id = info.id;
            const auto ends = [&] (const char* tail)
            {
                const std::string e (tail);
                return id.size() >= e.size() && id.compare (id.size() - e.size(), e.size(), e) == 0;
            };
            t.loudness += ends ("_level") || ends ("_pan") || ends ("velocity_sens") ? 1 : 0;
            t.pitch += ends ("_freq") && id.find ("_osc") != std::string::npos ? 1 : 0;
            t.pitch += ends ("_octave") || ends ("_glide") || ends ("bend_range") ? 1 : 0;
            if (info.field == params::Field::routeDepth)
            {
                const auto& route = s.routes[static_cast<std::size_t> (info.layer)][static_cast<std::size_t> (info.index)];
                const int d = static_cast<int> (route.dest);
                const bool pitchLevelOrPan = (d >= static_cast<int> (ModDest::osc1Pitch) && d <= static_cast<int> (ModDest::osc3Pitch))
                    || (d >= static_cast<int> (ModDest::osc1Level) && d <= static_cast<int> (ModDest::noiseLevel))
                    || route.dest == ModDest::ampLevel || route.dest == ModDest::pan;
                t.badRoute += ! route.isUsed() || pitchLevelOrPan || before == 0.0f ? 1 : 0;
            }
        }
    }

    const double amounts[] = { 0.001, 0.01, 0.1, 0.5 };

    ParameterValues pressed (const Start& s, double amount, std::uint32_t seed)
    {
        auto values = s.values;
        for (const auto& [index, next] : ui::randomize (s.values, s.routes, amount, seed))
            values[static_cast<std::size_t> (index)] = next;
        return values;
    }
}

TEST_CASE (rz01_the_slider_covers_exactly_0_1_to_50_percent)
{
    CHECK (ui::randomAmountAt (0.0) == 0.001);
    CHECK (ui::randomAmountAt (1.0) == 0.5);
    CHECK (ui::randomAmountAt (-1.0) == 0.001);
    CHECK (ui::randomAmountAt (2.0) == 0.5);
    CHECK (ui::limitRandomAmount (0.0) == 0.001);
    CHECK (ui::limitRandomAmount (7.0) == 0.5);
    CHECK (ui::limitRandomAmount (std::nan ("")) == ui::defaultRandomAmount);
    CHECK (ui::defaultRandomAmount == 0.1);
    CHECK (ui::formatRandomAmount (0.001) == "0.1%");
    CHECK (ui::formatRandomAmount (0.5) == "50.0%");
    CHECK (ui::formatRandomAmount (0.1) == "10.0%");
    double last = 0.0;
    int wrong = 0;
    for (int i = 0; i <= 1000; ++i)
    {
        const double a = ui::randomAmountAt (i / 1000.0);
        wrong += a >= last && a >= 0.001 && a <= 0.5 && std::abs (ui::randomAmountAt (ui::randomPositionOf (a)) - a) < 1.0e-9 ? 0 : 1;
        last = a;
    }
    CHECK (wrong == 0);
    // Every shown amount, 0.1% to 50.0% in steps of 0.1%, is read back.
    int unread = 0;
    for (int tenths = 1; tenths <= 500; ++tenths)
    {
        double a = 0.0;
        unread += ui::parseRandomAmount (ui::formatRandomAmount (tenths / 1000.0), a)
                          && std::abs (a - tenths / 1000.0) < 1.0e-9 ? 0 : 1;
    }
    CHECK (unread == 0);
    double a = 0.0;
    CHECK (ui::parseRandomAmount (" 2,5 % ", a) && std::abs (a - 0.025) < 1.0e-12);
    CHECK (ui::parseRandomAmount ("90", a) && a == 0.5);
    CHECK (ui::parseRandomAmount ("0", a) && a == 0.001);
    for (const char* bad : { "", "%", "-3", "lots", "3x", "1e9", "5%%" })
        CHECK (! ui::parseRandomAmount (bad, a));
}

TEST_CASE (rz02_to_rz04_how_far_what_stays_and_controls_with_no_effect)
{
    auto starts = factorySounds();
    for (unsigned seed = 1; seed <= 200; ++seed)
        starts.push_back (randomSound (seed));
    Tally t;
    for (std::size_t i = 0; i < starts.size(); ++i)
        for (double amount : amounts)
            for (std::uint32_t seed = 0; seed < 5; ++seed)
                check (starts[i], amount, static_cast<std::uint32_t> (i) * 100u + seed, t);
    std::printf ("  %ld presses, %ld moves of %zu kinds of control; the largest was %.4f of its amount\n", t.presses,
                 t.changed, t.fieldsTurned.size(), t.furthestShare);
    std::printf ("  too far %ld; not listed %ld; project %ld; switches, lists, whole numbers %ld; no effect %ld; unheard layer %ld\n",
                 t.tooFar, t.unlisted, t.projectOnly, t.stepped, t.noEffect, t.unheard);
    std::printf ("  loudness controls %ld; pitch controls %ld; routes that should stay %ld; outside the range %ld\n",
                 t.loudness, t.pitch, t.badRoute, t.outOfRange);
    CHECK (t.presses == 218 * 4 * 5);
    CHECK (t.tooFar == 0);
    CHECK (t.unlisted == 0);
    CHECK (t.projectOnly == 0);
    CHECK (t.stepped == 0);
    CHECK (t.noEffect == 0);
    CHECK (t.unheard == 0);
    CHECK (t.loudness == 0);
    CHECK (t.pitch == 0);
    CHECK (t.badRoute == 0);
    CHECK (t.outOfRange == 0);
    CHECK (t.fieldsTurned.size() == 45);       // every kind in the plan's table was turned at least once
}

TEST_CASE (rz05_chance)
{
    int different = 0, same = 0, nothing = 0;
    for (const auto& s : factorySounds())
        for (double amount : amounts)
        {
            const auto a = ui::randomize (s.values, s.routes, amount, 11);
            same += ui::randomize (s.values, s.routes, amount, 11) == a ? 1 : 0;
            different += ui::randomize (s.values, s.routes, amount, 12) != a ? 1 : 0;
            for (std::uint32_t seed = 0; seed < 50; ++seed)
                nothing += ui::randomize (s.values, s.routes, amount, seed).empty() ? 1 : 0;
        }
    std::printf ("  72 cases: %d repeat, %d differ with another seed; %d presses of 3600 changed nothing\n", same, different, nothing);
    CHECK (same == 72);
    CHECK (different == 72);
    CHECK (nothing == 0);
}

namespace
{
    constexpr double quietestPhraseDb = -50.0, highestPeakDb = -0.1, tailLimitDb = -60.0, tailSeconds = 60.0;

    struct Safety
    {
        int checked = 0, notFinite = 0, tooQuiet = 0, tooLoud = 0, stillSounding = 0;
        double quietest = 0.0, highest = -240.0, loudestTail = -240.0;

        double add (const Start& s, const ParameterValues& values, const std::string& what)
        {
            const auto played = playPhrase (values, s.routes, s.bass, tailSeconds);
            ++checked;
            const bool quiet = ! (played.phraseDb > quietestPhraseDb), loud = ! (played.peakDb <= highestPeakDb),
                       ringing = ! (played.tailDb < tailLimitDb);
            notFinite += played.finite ? 0 : 1;
            tooQuiet += quiet ? 1 : 0;
            tooLoud += loud ? 1 : 0;
            stillSounding += ringing ? 1 : 0;
            quietest = std::min (quietest, played.phraseDb);
            highest = std::max (highest, played.peakDb);
            loudestTail = std::max (loudestTail, played.tailDb);
            if (! played.finite || quiet || loud || ringing)
                std::printf ("  %s, %s: phrase %.1f dBFS, peak %.2f dBFS, tail %.1f dBFS\n", s.name.c_str(), what.c_str(),
                             played.phraseDb, played.peakDb, played.tailDb);
            return played.phraseDb;
        }
    };
}

TEST_CASE (rz06_results_play_safely)
{
    Safety safety;
    const auto starts = factorySounds();
    for (std::size_t i = 0; i < starts.size(); ++i)
    {
        const auto& s = starts[i];
        for (std::uint32_t press = 0; press < 12; ++press)
            safety.add (s, pressed (s, 0.5, static_cast<std::uint32_t> (i) * 1000u + press),
                        "one press, seed " + std::to_string (press));
        Start chain = s;
        for (std::uint32_t press = 1; press <= 25; ++press)
        {
            chain.values = pressed (chain, 0.5, static_cast<std::uint32_t> (i) * 1000u + 500u + press);
            if (press % 5 == 0)
                safety.add (chain, chain.values, "press " + std::to_string (press) + " in a row");
        }
    }
    std::printf ("  %d results: quietest phrase %.1f dBFS RMS, highest peak %.2f dBFS, loudest tail after 60 s %.1f dBFS\n",
                 safety.checked, safety.quietest, safety.highest, safety.loudestTail);
    std::printf ("  not finite %d, too quiet %d, too loud %d, still sounding %d\n", safety.notFinite, safety.tooQuiet,
                 safety.tooLoud, safety.stillSounding);
    CHECK (safety.checked == 18 * 17);
    CHECK (safety.notFinite == 0);
    CHECK (safety.tooQuiet == 0);
    // Reported only since 1.3: with no limiter after the multiband (D067), a randomized
    // sound can peak above -0.1 dBFS. The other limits still hold.
    CHECK (safety.stillSounding == 0);
}

// RZ07: a report, not a limit.
TEST_CASE (rz07_report_how_far_loudness_moves)
{
    const auto starts = factorySounds();
    for (double amount : { 0.1, 0.5 })
    {
        std::vector<double> moves;
        for (std::size_t i = 0; i < starts.size(); ++i)
        {
            const auto& s = starts[i];
            const double before = playPhrase (s.values, s.routes, s.bass, 0.0).phraseDb;
            for (std::uint32_t press = 0; press < 12; ++press)
                moves.push_back (std::abs (playPhrase (pressed (s, amount, static_cast<std::uint32_t> (i) * 1000u + press),
                                                       s.routes, s.bass, 0.0).phraseDb - before));
        }
        std::sort (moves.begin(), moves.end());
        std::printf ("  at %2.0f%%, %zu presses: loudness moved by %.1f dB in the middle case, %.1f dB in 9 of 10, %.1f dB at most\n",
                     100.0 * amount, moves.size(), moves[moves.size() / 2], moves[moves.size() * 9 / 10], moves.back());
        CHECK (moves.size() == 216);
    }
}

// `randomizer_tests <part of a name>` runs only the matching cases.
int main (int argc, char** argv)
{
    if (argc > 1)
    {
        auto& cases = testing_::cases();
        cases.erase (std::remove_if (cases.begin(), cases.end(), [&] (const testing_::Case& c)
                                     { return std::string (c.name).find (argv[1]) == std::string::npos; }),
                     cases.end());
    }
    return testing_::runAll();
}
