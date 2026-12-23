// S02 (docs/PHASE_22_24_PLAN.md): level and shape of the 12 factory sounds and the six
// starters. These numbers say nothing about whether a sound is any good: nobody has
// listened. `factory_tests table` prints the measurements.
#include "TestHarness.h"
#include "TestUtil.h"

#include "synth/Factory.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

using namespace testutil;
using namespace synth;

namespace
{
    constexpr double rate = 48000.0, heldSeconds = 3.0;
    constexpr double ceilingGain = 0.891251;                       // -1 dBFS

    struct Measure
    {
        std::string name;
        factory::Kind kind {};
        bool finite = true, endsIdle = false;
        double peakDb = -240.0, loudestDb = -240.0;
        double reach = -1.0;                                       // seconds: first 10 ms window within 6 dB
        double atOne = -240.0, atTwo = -240.0, atTwoAndHalf = -240.0;   // relative to the loudest
        double silentAfter = -1.0;                                 // seconds after release
        double lowShare = 0.0;                                     // energy below 1 kHz
    };

    // RMS of both channels together, in dB.
    double level (const Rig& rig, std::size_t from, std::size_t length)
    {
        double sum = 0.0;
        for (std::size_t i = from; i < from + length; ++i)
            sum += static_cast<double> (rig.left[i]) * rig.left[i] + static_cast<double> (rig.right[i]) * rig.right[i];
        return toDb (std::sqrt (sum / (2.0 * static_cast<double> (length))));
    }

    double shareBelow (const Rig& rig, std::size_t length, double hz)
    {
        std::size_t size = 1;
        while (size < length)
            size <<= 1;
        std::vector<std::complex<double>> a (size);
        for (std::size_t i = 0; i < length; ++i)
            a[i] = 0.5 * (static_cast<double> (rig.left[i]) + rig.right[i]);
        fft (a);
        double low = 0.0, all = 0.0;
        for (std::size_t b = 1; b < size / 2; ++b)
        {
            const double energy = std::norm (a[b]);
            all += energy;
            if (static_cast<double> (b) * rate / static_cast<double> (size) < hz)
                low += energy;
        }
        return all > 0.0 ? low / all : 0.0;
    }

    Measure measure (const factory::Recipe& recipe)
    {
        Measure m;
        m.name = recipe.name;
        m.kind = recipe.kind;
        const auto sound = factory::build (recipe);
        AudioSession session;
        session.routes = sound.routes;
        auto patch = std::make_unique<Patch>();
        buildPatch (*patch, params::table(), sound.values, session);

        Rig rig (*patch, rate, 2);
        const int note = recipe.kind == factory::Kind::bass ? 36 : 60;
        rig.on (note, 100);
        rig.seconds (heldSeconds);
        rig.off (note);
        const auto released = rig.left.size();
        rig.seconds (12.0);

        for (const auto* channel : { &rig.left, &rig.right })
            for (float v : *channel)
                m.finite = m.finite && std::isfinite (v);
        m.peakDb = toDb (std::max (peak (rig.left, 0, rig.left.size()), peak (rig.right, 0, rig.right.size())));

        const auto window = static_cast<std::size_t> (rate * 0.1), step = static_cast<std::size_t> (rate * 0.01);
        for (std::size_t at = 0; at + window <= released; at += step / 10)
            m.loudestDb = std::max (m.loudestDb, level (rig, at, window));
        for (std::size_t at = 0; at + step <= released; at += step / 10)
            if (level (rig, at, step) >= m.loudestDb - 6.0)
            {
                m.reach = static_cast<double> (at) / rate;
                break;
            }
        const auto relativeAt = [&] (double seconds)
        {
            return level (rig, static_cast<std::size_t> (seconds * rate), window) - m.loudestDb;
        };
        m.atOne = relativeAt (1.0);
        m.atTwo = relativeAt (2.0);
        m.atTwoAndHalf = relativeAt (2.5);

        // The first moment after which every 100 ms window stays below -80 dBFS.
        double quietFrom = -1.0;
        for (std::size_t at = released; at + window <= rig.left.size(); at += window)
        {
            if (level (rig, at, window) < -80.0)
                quietFrom = quietFrom < 0.0 ? static_cast<double> (at - released) / rate : quietFrom;
            else
                quietFrom = -1.0;
        }
        m.silentAfter = quietFrom;
        m.endsIdle = rig.engine->activeVoiceCount() == 0;
        m.lowShare = shareBelow (rig, released, 1000.0);
        return m;
    }

    const std::vector<Measure>& all()
    {
        static const std::vector<Measure> list = []
        {
            std::vector<Measure> out;
            for (const auto* recipes : { &factory::starters(), &factory::sounds() })
                for (const auto& r : *recipes)
                    out.push_back (measure (r));
            return out;
        }();
        return list;
    }

    void printTable()
    {
        std::printf ("%-16s %-6s %7s %8s %7s %7s %7s %7s %8s %6s %s\n", "sound", "kind", "peak", "loudest",
                     "reach", "at1.0", "at2.0", "at2.5", "silent", "<1k", "idle");
        for (const auto& m : all())
            std::printf ("%-16s %-6s %7.2f %8.2f %7.3f %7.1f %7.1f %7.1f %8.2f %5.1f%% %s\n", m.name.c_str(),
                         factory::kindNames[static_cast<int> (m.kind)], m.peakDb, m.loudestDb, m.reach, m.atOne, m.atTwo,
                         m.atTwoAndHalf, m.silentAfter, 100.0 * m.lowShare, m.endsIdle ? "yes" : "NO");
    }

    // A measurement, not a test: an 8-note chord held, 48 kHz, 2x, 512-sample blocks.
    void printCost()
    {
        std::printf ("%-16s %9s %9s %10s %7s\n", "sound", "median ms", "p99 ms", "of 10.67ms", "voices");
        for (const auto* recipes : { &factory::starters(), &factory::sounds() })
            for (const auto& r : *recipes)
            {
                const auto sound = factory::build (r);
                AudioSession session;
                session.routes = sound.routes;
                auto patch = std::make_unique<Patch>();
                buildPatch (*patch, params::table(), sound.values, session);
                std::vector<double> times;
                int voices = 0;
                for (int run = 0; run < 3; ++run)
                {
                    Rig rig (*patch, rate, 2);
                    const int notes[] = { 36, 43, 48, 52, 55, 60, 64, 67 };
                    for (int n : notes)
                        rig.on (n, 100);
                    rig.left.reserve (512 * 200);
                    rig.right.reserve (512 * 200);
                    for (int block = 0; block < 100; ++block)
                    {
                        // Notes are struck again so that plucked sounds keep playing.
                        if (block % 20 == 19)
                            for (int n : notes)
                                rig.on (n, 100);
                        const auto start = std::chrono::steady_clock::now();
                        rig.render (512);
                        times.push_back (std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count());
                        voices = std::max (voices, rig.engine->activeVoiceCount());
                    }
                }
                std::sort (times.begin(), times.end());
                const double median = times[times.size() / 2], p99 = times[times.size() * 99 / 100];
                std::printf ("%-16s %9.3f %9.3f %9.1f%% %7d\n", r.name, median, p99, 100.0 * median / (512.0 / 48.0), voices);
            }
    }

    bool report (bool ok, const Measure& m, const char* what)
    {
        if (! ok)
            std::printf ("  %s: %s\n", m.name.c_str(), what);
        return ok;
    }
}

TEST_CASE (recipes_are_well_formed)
{
    CHECK (factory::sounds().size() == 12);
    CHECK (factory::starters().size() == static_cast<std::size_t> (factory::numKinds));
    std::set<std::string> ids, names;
    std::array<int, factory::numKinds> perKind {};
    for (const auto* recipes : { &factory::starters(), &factory::sounds() })
        for (const auto& r : *recipes)
        {
            int problems = -1;
            const auto built = factory::build (r, &problems);
            if (problems != 0)
                std::printf ("  %s: %d problems\n", r.name, problems);
            CHECK (problems == 0);
            CHECK (ids.insert (r.id).second);
            CHECK (names.insert (r.name).second);
            CHECK (std::strlen (r.note) > 0);
            const std::string tags = "," + std::string (r.tags) + ",";
            CHECK (tags.find ("," + std::string (factory::kindNames[static_cast<int> (r.kind)]) + ",") != std::string::npos);
            CHECK (factory::find (r.id) == &r);
            if (recipes == &factory::sounds())
                ++perKind[static_cast<std::size_t> (r.kind)];
            // Project controls stay at their defaults.
            const auto defaults = defaultValues();
            for (std::size_t i = 0; i < defaults.size(); ++i)
                if (! params::isInPreset (params::table()[i]))
                    CHECK (built.values[i] == defaults[i]);
        }
    for (int n : perKind)
        CHECK (n == 2);
    for (std::size_t i = 0; i < factory::starters().size(); ++i)
        CHECK (static_cast<std::size_t> (factory::starters()[i].kind) == i);
    CHECK (factory::find ("f-nothing") == nullptr);
}

// Starters have one layer and no effects.
TEST_CASE (starters_are_plain)
{
    for (const auto& r : factory::starters())
    {
        const auto built = factory::build (r);
        AudioSession session;
        session.routes = built.routes;
        auto p = std::make_unique<Patch>();
        buildPatch (*p, params::table(), built.values, session);
        const auto& fx = p->layer[0].fx;
        CHECK (! p->layer[1].enabled);
        CHECK (! p->layer[2].enabled);
        CHECK (fx.saturation == SaturationType::off);
        CHECK (! fx.lowPassOn && ! fx.ringOn && ! fx.phaserOn && ! fx.delayOn && ! fx.delay2On && ! fx.chorusOn);
        CHECK (! p->reverb.on && ! p->sequencer.on && ! p->layer[0].arp.on);
    }
}

TEST_CASE (s02_every_sound_is_safe_and_in_the_level_range)
{
    double quietest = 100.0, loudest = -240.0;
    for (const auto& m : all())
    {
        CHECK (report (m.finite, m, "not finite"));
        CHECK (report (m.peakDb <= toDb (ceilingGain) + 0.001, m, "above the ceiling"));
        CHECK (report (m.loudestDb >= -30.0 && m.loudestDb <= -6.0, m, "level outside -30..-6 dBFS"));
        CHECK (report (m.silentAfter >= 0.0 && m.silentAfter <= 12.0, m, "not below -80 dBFS in 12 s"));
        CHECK (report (m.endsIdle, m, "voices still playing"));
        quietest = std::min (quietest, m.loudestDb);
        loudest = std::max (loudest, m.loudestDb);
    }
    std::printf ("  loudest 100 ms RMS: %.1f to %.1f dBFS (spread %.1f dB)\n", quietest, loudest, loudest - quietest);
    CHECK (loudest - quietest <= 14.0);
}

TEST_CASE (s02_every_sound_has_the_shape_of_its_kind)
{
    for (const auto& m : all())
    {
        switch (m.kind)
        {
            case factory::Kind::pluck:
                CHECK (report (m.atOne <= -20.0, m, "a pluck must have fallen 20 dB at 1.0 s"));
                break;
            case factory::Kind::pad:
                CHECK (report (m.reach >= 0.15, m, "a pad must not arrive before 150 ms"));
                CHECK (report (m.atTwoAndHalf >= -8.0, m, "a pad must hold within 8 dB"));
                break;
            case factory::Kind::lead:
                CHECK (report (m.reach >= 0.0 && m.reach <= 0.06, m, "a lead must arrive within 60 ms"));
                CHECK (report (m.atTwoAndHalf >= -10.0, m, "a lead must hold within 10 dB"));
                break;
            case factory::Kind::bass:
                CHECK (report (m.lowShare >= 0.8, m, "a bass needs 80% below 1 kHz"));
                CHECK (report (m.reach >= 0.0 && m.reach <= 0.06, m, "a bass must arrive within 60 ms"));
                break;
            case factory::Kind::brass:
                CHECK (report (m.reach >= 0.02 && m.reach <= 0.25, m, "brass must arrive between 20 and 250 ms"));
                CHECK (report (m.atTwo >= -10.0, m, "brass must hold within 10 dB"));
                break;
            case factory::Kind::keys:
                CHECK (report (m.reach >= 0.0 && m.reach <= 0.04, m, "keys must arrive within 40 ms"));
                CHECK (report (m.atTwoAndHalf <= -4.0 && m.atTwoAndHalf >= -40.0, m, "keys must fade 4 to 40 dB"));
                break;
        }
    }
}

int main (int argc, char** argv)
{
    if (argc > 1 && std::strcmp (argv[1], "table") == 0)
    {
        printTable();
        return 0;
    }
    if (argc > 1 && std::strcmp (argv[1], "cpu") == 0)
    {
        printCost();
        return 0;
    }
    return testing_::runAll();
}
