// Q01 to Q03, Q12 and Q13 of docs/PHASE_3_PLAN.md, through the processor.
//   route_history_tests           everything
//   route_history_tests quick     Q12 with a tenth of the sequences, for the slow checked builds
#include "PluginRig.h"
#include "TestHarness.h"

#include <cmath>
#include <functional>

using namespace testutil;
using namespace synth;

namespace
{
    bool quick = false;

    session::Data sessionOf (SynthProcessor& p)
    {
        juce::MemoryBlock bytes;
        p.getStateInformation (bytes);
        return session::read (bytes.getData(), static_cast<int> (bytes.getSize())).data;
    }

    RouteIdentity randomRoute (PatchMaker& make)
    {
        return { static_cast<ModSource> (1 + make.pick (numModSources - 1)),
                 static_cast<ModDest> (1 + make.pick (numModDests - 1)),
                 make.chance (25) ? static_cast<ModSource> (make.pick (numModSources)) : ModSource::none };
    }

    // Plays the same events through the engine alone, with the plug-in's sound and settings.
    void renderEngine (SynthProcessor& plugin, double rate, const std::vector<Midi>& events,
                       std::vector<float>& left, std::vector<float>& right, int total, int block)
    {
        SynthEngine::Options options;
        options.fixedLatencySamples = 18;
        auto engine = std::make_unique<SynthEngine>();
        engine->prepare (rate, options);
        AudioSession session;
        session.routes = plugin.routeTable();
        session.voicePool = plugin.voicePool();
        // As the plug-in does: an empty wave slot is a sine.
        const auto sound = plugin.currentSession().sound;
        session.snapshots = sound.snapshots;
        std::vector<std::shared_ptr<const WaveTable>> tables;
        for (std::size_t w = 0; w < session.tables.size(); ++w)
        {
            tables.push_back (WaveTable::build (sound.waves[w] != nullptr ? *sound.waves[w] : sineWave()));
            session.tables[w] = tables.back().get();
        }
        Patch patch;
        buildPatch (patch, params::table(), plugin.currentValues(), session);
        engine->setTempo (120.0);
        engine->setPatch (patch);
        left.assign (static_cast<std::size_t> (total), 0.0f);
        right = left;
        std::size_t next = 0;
        int position = 0;
        const auto renderTo = [&] (int end)
        {
            if (end > position)
            {
                engine->render (left.data() + position, right.data() + position, end - position);
                position = end;
            }
        };
        for (int done = 0; done < total;)
        {
            const int n = std::min (block, total - done);
            while (next < events.size() && events[next].at < done + n)
            {
                const auto& e = events[next++];
                renderTo (e.at);
                const std::uint8_t d[3] { static_cast<std::uint8_t> (e.status), static_cast<std::uint8_t> (e.a),
                                          static_cast<std::uint8_t> (e.b) };
                engine->handleMidi (d, (e.status & 0xF0) == 0xD0 ? 2 : 3);
            }
            done += n;
            renderTo (done);
        }
    }

    double largestDifference (const std::vector<float>& a, const std::vector<float>& b)
    {
        double d = 0.0;
        for (std::size_t i = 0; i < a.size() && i < b.size(); ++i)
            d = std::max (d, std::abs (static_cast<double> (a[i]) - static_cast<double> (b[i])));
        return d;
    }
}

// ---------------------------------------------------------------- Q01

TEST_CASE (q01_route_editing_matches_a_simple_model)
{
    PatchMaker make (3001);
    Host h;
    auto& plugin = *h.plugin;
    session::Data model;                                    // starts as Init
    int differences = 0, rendered = 0, renderDifferent = 0, audible = 0;
    int counts[5] {};
    for (int action = 0; action < 2000; ++action)
    {
        const int kind = make.pick (100);
        // Mostly the first few slots, so that every kind of action happens often; and all 64 sometimes.
        const int slot = make.chance (70) ? make.pick (10) : make.pick (numRoutes);
        auto& route = model.routes[0][static_cast<std::size_t> (slot)];
        const auto depth = static_cast<std::size_t> (SynthProcessor::routeDepthParameter (slot));
        if (kind < 35)
        {
            const auto next = randomRoute (make);
            const bool expected = ! route.isUsed();
            differences += plugin.addRoute (slot, next) == expected ? 0 : 1;
            if (expected) { route = next; model.values[depth] = 0.0f; ++counts[0]; }
        }
        else if (kind < 50)
        {
            const auto next = randomRoute (make);
            const bool expected = route.isUsed() && ! (route == next);
            differences += plugin.changeRoute (slot, next) == expected ? 0 : 1;
            if (expected) { route = next; ++counts[1]; }
        }
        else if (kind < 80)
        {
            const float position = static_cast<float> (make.between (0.0f, 1.0f));
            const int index = static_cast<int> (depth);
            if (make.chance (50))
                plugin.editParameter (index, position);
            else
            {
                plugin.beginEdit (index);
                plugin.continueEdit (index, 0.5f);
                plugin.continueEdit (index, position);
                plugin.endEdit (index);
            }
            model.values[depth] = params::fromNormalised (params::table()[depth], position);
            ++counts[2];
        }
        else if (kind < 99)
        {
            const bool expected = route.isUsed();
            differences += plugin.removeRoute (slot) == expected ? 0 : 1;
            if (expected) { route = {}; model.values[depth] = 0.0f; ++counts[3]; }
        }
        else
        {   // Fill up now and then, so that "all 64 used" is reached.
            for (int s = 0; s < numRoutes; ++s)
                if (! model.routes[0][static_cast<std::size_t> (s)].isUsed())
                {
                    const auto next = randomRoute (make);
                    differences += plugin.lowestFreeRouteSlot() == s && plugin.addRoute (s, next) ? 0 : 1;
                    model.routes[0][static_cast<std::size_t> (s)] = next;
                    model.values[static_cast<std::size_t> (SynthProcessor::routeDepthParameter (s))] = 0.0f;
                }
            differences += plugin.lowestFreeRouteSlot() == -1 ? 0 : 1;
            ++counts[4];
        }
        int free = -1;
        for (int s = 0; s < numRoutes && free < 0; ++s)
            if (! model.routes[0][static_cast<std::size_t> (s)].isUsed())
                free = s;
        differences += plugin.routeTable() == model.routes && plugin.currentValues() == model.values
                       && plugin.lowestFreeRouteSlot() == free ? 0 : 1;
        // The saved text, leaving aside the preset mark that the model does not keep.
        auto saved = sessionOf (plugin);
        auto expected = model;
        expected.presetModified = saved.presetModified;
        differences += session::toXmlText (saved) == session::toXmlText (expected) ? 0 : 1;

        if (action % 100 == 99)
        {
            std::vector<Midi> events { { 0, 0xB0, 1, 90 }, { 0, 0x90, 52, 100 }, { 3000, 0x90, 67, 80 },
                                       { 5000, 0xE0, 0, 90 }, { 7000, 0xD0, 80, 0 }, { 9000, 0x80, 52, 0 } };
            Host copy;
            load (*copy.plugin, sessionOf (plugin));
            copy.prepare (48000.0);
            copy.play (events, 12000, [] { return 333; });
            std::vector<float> left, right;
            renderEngine (*copy.plugin, 48000.0, events, left, right, 12000, 333);
            ++rendered;
            renderDifferent += sameBits (copy.left, left) && sameBits (copy.right, right) ? 0 : 1;
            audible += peak (left, 0, left.size()) > 1.0e-3 ? 1 : 0;
        }
    }
    std::printf ("  2000 actions (%d adds, %d changes, %d depths, %d removes, %d fills): %d differences; "
                 "%d renders (%d audible), %d not bit-exact\n",
                 counts[0], counts[1], counts[2], counts[3], counts[4], differences, rendered, audible, renderDifferent);
    CHECK (differences == 0);
    CHECK (rendered == 20 && renderDifferent == 0);
    CHECK (counts[0] > 100 && counts[1] > 50 && counts[2] > 100 && counts[3] > 100 && counts[4] > 0);
}

// ---------------------------------------------------------------- Q02

namespace
{
    struct Setup
    {
        std::vector<std::pair<const char*, float>> settings;
        std::vector<std::pair<RouteIdentity, float>> otherRoutes;     // route and depth
        std::vector<Midi> events;
        int waveOscillator = -1;      // this oscillator gets a two-frame wave table
    };

    // A setup in which this destination can be heard when it moves.
    Setup setupFor (ModDest dest)
    {
        Setup s;
        s.events = { { 0, 0xB0, 1, 100 }, { 0, 0x90, 57, 100 } };
        const int d = static_cast<int> (dest);
        const auto within = [d] (ModDest first, int count) { return d >= static_cast<int> (first) && d < static_cast<int> (first) + count; };
        const char* const levels[] = { "l1_osc1_level", "l1_osc2_level", "l1_osc3_level" };
        const char* const waves[] = { "l1_osc1_wave", "l1_osc2_wave", "l1_osc3_wave" };
        for (const char* id : levels)
            s.settings.push_back ({ id, 40.0f });
        if (within (ModDest::osc1Shape, 3))
            for (const char* id : waves) s.settings.push_back ({ id, 0.0f });        // triangle
        if (within (ModDest::osc1Width, 3))
            for (const char* id : waves) s.settings.push_back ({ id, 2.0f });        // pulse
        s.settings.push_back ({ "l1_svf_cutoff", 1200.0f });
        s.settings.push_back ({ "l1_ladder_cutoff", 1500.0f });
        if (within (ModDest::osc1Position, 3))
            s.waveOscillator = d - static_cast<int> (ModDest::osc1Position);   // position needs frames to move through
        if (within (ModDest::osc1Fm, 3))
        {   // FM needs a source.
            const char* const from[] = { "l1_osc1_fm_from", "l1_osc2_fm_from", "l1_osc3_fm_from" };
            s.settings.push_back ({ from[d - static_cast<int> (ModDest::osc1Fm)], 1.0f });
        }
        if (within (ModDest::lfo1Rate, 4))
        {   // The LFO must be heard somewhere for its speed to matter.
            const auto lfo = static_cast<ModSource> (static_cast<int> (ModSource::lfo1) + d - static_cast<int> (ModDest::lfo1Rate));
            s.otherRoutes.push_back ({ { lfo, ModDest::ampLevel, ModSource::none }, 0.5f });
        }
        return s;
    }

    // Returns the largest difference between depth 0 and `depth`, and whether the plug-in
    // matched the engine alone.
    std::pair<double, bool> routeEffect (const Setup& setup, RouteIdentity route, float depthPosition)
    {
        constexpr int total = 48000;
        std::vector<float> without, withoutRight;
        double difference = 0.0;
        bool matches = true;
        for (const float position : { 0.5f, depthPosition })
        {
            Host h;
            if (setup.waveOscillator >= 0)
            {   // A sine frame, then a square frame.
                auto wave = std::make_shared<WaveData>();
                wave->samples.resize (2 * waveFrameSize);
                for (int i = 0; i < waveFrameSize; ++i)
                {
                    wave->samples[static_cast<std::size_t> (i)] = static_cast<std::int16_t> (
                        std::lround (30000.0 * std::sin (6.283185307179586 * i / waveFrameSize)));
                    wave->samples[static_cast<std::size_t> (waveFrameSize + i)] = static_cast<std::int16_t> (
                        i < waveFrameSize / 2 ? 30000 : -30000);
                }
                CHECK (h.plugin->setWave (0, setup.waveOscillator, wave, 2, "Wave"));
            }
            for (const auto& [id, value] : setup.settings)
                h.set (id, value);
            int slot = 0;
            for (const auto& [other, depth] : setup.otherRoutes)
            {
                CHECK (h.plugin->addRoute (slot, other));
                h.plugin->editParameter (SynthProcessor::routeDepthParameter (slot++), 0.5f + 0.5f * depth);
            }
            CHECK (h.plugin->addRoute (slot, route));
            h.plugin->editParameter (SynthProcessor::routeDepthParameter (slot), position);
            h.prepare (48000.0);
            h.play (setup.events, total, [] { return 480; });
            if (position == 0.5f)
            {
                without = h.left;
                withoutRight = h.right;
                continue;
            }
            difference = std::max (largestDifference (h.left, without), largestDifference (h.right, withoutRight));
            std::vector<float> left, right;
            renderEngine (*h.plugin, 48000.0, setup.events, left, right, total, 480);
            matches = sameBits (h.left, left) && sameBits (h.right, right);
        }
        return { difference, matches };
    }
}

TEST_CASE (q02_every_source_and_destination_changes_the_sound)
{
    int checked = 0, silent = 0, mismatched = 0;
    double smallest = 1.0e9;
    const auto check = [&] (const Setup& setup, RouteIdentity route, float position)
    {
        const auto [difference, matches] = routeEffect (setup, route, position);
        ++checked;
        smallest = std::min (smallest, difference);
        if (! (difference > 0.001))
        {
            ++silent;
            std::printf ("  no effect: %s to %s (%.6f)\n", modSourceNames[static_cast<int> (route.source)],
                         modDestNames[static_cast<int> (route.dest)], difference);
        }
        mismatched += matches ? 0 : 1;
    };
    // Every source, into the ladder cutoff.
    for (int s = 1; s < numModSources; ++s)
    {
        const auto source = static_cast<ModSource> (s);
        auto setup = setupFor (ModDest::ladderCutoff);
        setup.settings.push_back ({ "l1_env2_attack", 0.2f });
        setup.settings.push_back ({ "l1_env3_attack", 0.3f });
        if (source == ModSource::padX)            setup.settings.push_back ({ "global_xy_x", 80.0f });
        if (source == ModSource::padY)            setup.settings.push_back ({ "global_xy_y", -70.0f });
        if (source == ModSource::key)             setup.events = { { 0, 0x90, 84, 100 } };
        if (source == ModSource::pitchBend)       setup.events.push_back ({ 100, 0xE0, 0, 120 });
        if (source == ModSource::channelPressure) setup.events.push_back ({ 100, 0xD0, 110, 0 });
        if (source == ModSource::polyPressure)    setup.events.push_back ({ 100, 0xA0, 57, 110 });
        check (setup, { source, ModDest::ladderCutoff, ModSource::none }, 0.1f);     // depth -80%
    }
    // Every destination, from the mod wheel held still.
    for (int d = 1; d < numModDests; ++d)
    {
        const auto dest = static_cast<ModDest> (d);
        check (setupFor (dest), { ModSource::modWheel, dest, ModSource::none }, 0.9f);   // depth +80%
    }
    std::printf ("  %d routes (%d sources, %d destinations): %d without effect (smallest difference %.4f), "
                 "%d not bit-exact with the engine\n", checked, numModSources - 1, numModDests - 1, silent, smallest, mismatched);
    CHECK (checked == numModSources - 1 + numModDests - 1 && silent == 0 && mismatched == 0);
}

// ---------------------------------------------------------------- Q03

namespace
{
    // The P12 starting sound.
    void p12Sound (Host& h)
    {
        h.set ("l1_svf_cutoff", 2000.0f);
        h.set ("l1_ladder_cutoff", 2000.0f);
        h.set ("l1_svf_res", 30.0f);
        h.set ("l1_ladder_res", 30.0f);
    }

    struct RouteAction
    {
        std::string name;
        std::function<void (Host&)> arrange, act;
        std::vector<std::pair<const char*, float>> settings;
    };

    double measureAction (const RouteAction& action, double rate)
    {
        constexpr int shots = 20;
        const auto settle = static_cast<int> (rate);
        const auto window = static_cast<std::size_t> (0.25 * rate);
        const double ramp = 0.005 * rate;
        double worst = 0.0;
        for (int shot = 0; shot < shots; ++shot)
        {
            Host h (rate);
            p12Sound (h);
            for (const auto& [id, value] : action.settings)
                h.set (id, value);
            action.arrange (h);
            h.prepare (rate);
            h.midi (0xB0, 1, 64);                       // a still mod wheel
            h.on (57, 127);
            h.process (settle);
            h.process (static_cast<int> (shot * rate / (220.0 * shots)));
            const auto at = h.left.size();
            action.act (h);
            h.process (settle);
            h.process (static_cast<int> (window));
            const auto end = h.left.size();
            for (const auto* channel : { &h.left, &h.right })
            {
                const double before = maxStep (*channel, at - window, at), after = maxStep (*channel, end - window, end);
                const double a = peak (*channel, at - window, at), b = peak (*channel, end - window, end);
                const double bound = std::max (before, after) + 1.2 * (a + b) / ramp;
                const double step = maxStep (*channel, at, at + static_cast<std::size_t> (settle));
                worst = std::max (worst, bound > 0.0 ? step / bound : (step > 0.0 ? 1.0e9 : 0.0));
            }
        }
        return worst;
    }

    // Slot 0 with this identity and a depth of -100 to 100%.
    void putRoute (Host& h, RouteIdentity route, float depth)
    {
        CHECK (h.plugin->addRoute (0, route));
        h.plugin->editParameter (SynthProcessor::routeDepthParameter (0), 0.5f + depth / 200.0f);
    }

    std::vector<RouteAction> actionsFor (ModDest dest, ModDest otherDest)
    {
        const std::string to = modDestNames[static_cast<int> (dest)];
        const RouteIdentity base { ModSource::velocity, dest, ModSource::none };
        std::vector<std::pair<const char*, float>> settings;
        if (dest == ModDest::osc1Level || dest == ModDest::osc2Level || dest == ModDest::osc3Level)
            settings = { { "l1_osc1_level", 50.0f }, { "l1_osc2_level", 30.0f }, { "l1_osc3_level", 30.0f } };
        if (dest == ModDest::mixerDrive)
            settings = { { "l1_mix_drive", 20.0f } };
        if (dest == ModDest::osc1Shape)  settings = { { "l1_osc1_wave", 0.0f } };
        if (dest == ModDest::osc1Width)  settings = { { "l1_osc1_wave", 2.0f } };
        if (dest >= ModDest::lfo1Rate)   settings = {};

        std::vector<RouteAction> list;
        for (const float depth : { 100.0f, -100.0f })
        {
            const std::string at = " " + to + (depth > 0 ? " +100%" : " -100%");
            // Add: the new route has no depth; then the depth arrives at once.
            list.push_back ({ "add then set depth," + at, [] (Host&) {},
                              [base, depth] (Host& h) { h.plugin->addRoute (0, base);
                                                        h.process (64);
                                                        h.plugin->editParameter (SynthProcessor::routeDepthParameter (0),
                                                                                 0.5f + depth / 200.0f); }, settings });
            list.push_back ({ "remove," + at, [base, depth] (Host& h) { putRoute (h, base, depth); },
                              [] (Host& h) { h.plugin->removeRoute (0); }, settings });
            list.push_back ({ "undo a remove," + at,
                              [base, depth] (Host& h) { putRoute (h, base, depth); h.plugin->removeRoute (0); },
                              [] (Host& h) { h.plugin->undo(); }, settings });
            const RouteIdentity wheel { ModSource::modWheel, dest, ModSource::none };
            const RouteIdentity moved { ModSource::velocity, otherDest, ModSource::none };
            const RouteIdentity through { ModSource::velocity, dest, ModSource::modWheel };
            const std::pair<const char*, RouteIdentity> changes[] = { { "source", wheel }, { "destination", moved },
                                                                      { "second controller", through } };
            for (const auto& [what, changed] : changes)
            {
                const RouteIdentity next = changed;
                list.push_back ({ std::string ("change ") + what + "," + at,
                                  [base, depth] (Host& h) { putRoute (h, base, depth); },
                                  [next] (Host& h) { h.plugin->changeRoute (0, next); }, settings });
                list.push_back ({ std::string ("change ") + what + " back," + at,
                                  [next, depth] (Host& h) { putRoute (h, next, depth); },
                                  [base] (Host& h) { h.plugin->changeRoute (0, base); }, settings });
            }
        }
        return list;
    }
}

TEST_CASE (q03_route_edits_stay_within_the_step_bound)
{
    int over = 0, total = 0;
    double worst = 0.0;
    std::string worstName;
    const std::pair<ModDest, ModDest> judged[] = {
        { ModDest::osc1Level, ModDest::pan }, { ModDest::osc2Level, ModDest::osc1Level }, { ModDest::osc3Level, ModDest::osc2Level },
        { ModDest::noiseLevel, ModDest::ampLevel }, { ModDest::mixerDrive, ModDest::noiseLevel },
        { ModDest::ampLevel, ModDest::mixerDrive }, { ModDest::pan, ModDest::ampLevel } };
    for (const double rate : { 48000.0, 192000.0 })
        for (const auto& [dest, other] : judged)
            for (const auto& action : actionsFor (dest, other))
            {
                const double ratio = measureAction (action, rate);
                ++total;
                if (ratio > worst) { worst = ratio; worstName = action.name; }
                if (ratio > 1.0)
                {
                    ++over;
                    std::printf ("  OVER at %.0f Hz: %s: %.3f x bound\n", rate, action.name.c_str(), ratio);
                }
            }
    std::printf ("  %d judged route edits (20 timings each, 48 and 192 kHz): %d over the bound; worst %.3f x bound (%s)\n",
                 total, over, worst, worstName.c_str());
    CHECK (over == 0);

    // Reported only: every other destination.
    for (const auto dest : { ModDest::osc1Pitch, ModDest::osc1Shape, ModDest::osc1Width, ModDest::svfCutoff,
                             ModDest::ladderCutoff, ModDest::svfResonance, ModDest::ladderResonance, ModDest::lfo1Rate })
    {
        double highest = 0.0;
        for (const auto& action : actionsFor (dest, dest == ModDest::svfCutoff ? ModDest::ladderCutoff : ModDest::svfCutoff))
            if (action.name.find ("change destination") == std::string::npos)
                highest = std::max (highest, measureAction (action, 48000.0));
        std::printf ("  reported only: %s: worst %.3f x bound\n", modDestNames[static_cast<int> (dest)], highest);
    }
}

// ---------------------------------------------------------------- Q12 and Q13

namespace
{
    // A deliberately plain model of section 3: states are compared item by item.
    struct State
    {
        ParameterValues values = defaultValues();
        RouteTable routes {};
        std::string name;
        bool compared = true;                   // false: modified until a load or save
        ParameterValues reference = defaultValues();
        RouteTable referenceRoutes {};

        bool modified() const
        {
            if (! compared || ! (routes == referenceRoutes))
                return true;
            for (std::size_t i = 0; i < values.size(); ++i)
            {
                const auto& info = params::table()[i];
                if (params::isInPreset (info)
                    && std::abs (params::toNormalised (info, values[i]) - params::toNormalised (info, reference[i])) > 1.0e-6f)
                    return true;
            }
            return false;
        }
    };

    struct Entry
    {
        State before, after;
        bool preset = false;                    // a load or Init: the mark comes back too
        int mergeable = -1;
    };

    struct Model
    {
        State now;
        std::vector<Entry> done, undone;
        int mergeParameter = -1;
        double mergeTime = 0.0;

        static bool sameMark (const State& a, const State& b)
        {
            if (a.name != b.name || a.compared != b.compared) return false;
            return ! a.compared || (a.reference == b.reference && a.referenceRoutes == b.referenceRoutes);
        }
        static bool changesSomething (const Entry& e)
        {
            return ! (e.before.values == e.after.values && e.before.routes == e.after.routes)
                   || (e.preset && ! sameMark (e.before, e.after));
        }
        void record (const State& before, bool preset)
        {
            Entry e { before, now, preset, -1 };
            if (! changesSomething (e))
                return;
            undone.clear();
            done.push_back (std::move (e));
            if (done.size() > 100)
                done.erase (done.begin());
            mergeParameter = -1;
        }
        void notch (const State& before, int index, double seconds)
        {
            const auto i = static_cast<std::size_t> (index);
            const bool changes = before.values[i] != now.values[i];
            if (mergeParameter == index && undone.empty() && ! done.empty() && seconds - mergeTime < 0.5)
            {
                mergeTime = seconds;
                if (! changes) return;
                done.back().after.values[i] = now.values[i];
                if (done.back().after.values[i] == done.back().before.values[i])
                {
                    done.pop_back();
                    mergeParameter = -1;
                }
                return;
            }
            if (! changes) return;
            record (before, false);
            mergeParameter = index;
            mergeTime = seconds;
        }
        bool step (bool redoing)
        {
            auto& from = redoing ? undone : done;
            if (from.empty())
                return false;
            const Entry e = from.back();
            from.pop_back();
            const State& target = redoing ? e.after : e.before;
            const State& other = redoing ? e.before : e.after;
            for (std::size_t i = 0; i < now.values.size(); ++i)
                if (e.before.values[i] != e.after.values[i])
                    now.values[i] = target.values[i];
            for (std::size_t l = 0; l < numLayers; ++l)
                for (std::size_t r = 0; r < numRoutes; ++r)
                    if (! (target.routes[l][r] == other.routes[l][r]))
                        now.routes[l][r] = target.routes[l][r];
            if (e.preset && ! sameMark (e.before, e.after))
            {
                now.name = target.name;
                now.compared = target.compared;
                now.reference = target.reference;
                now.referenceRoutes = target.referenceRoutes;
            }
            (redoing ? done : undone).push_back (e);
            mergeParameter = -1;
            return true;
        }
    };

    struct Presets
    {
        juce::File folder = juce::File::createTempFile ("history");
        std::vector<State> sounds;
        std::vector<juce::String> names;
        explicit Presets (PatchMaker& make)
        {
            folder.createDirectory();
            for (int i = 0; i < 4; ++i)
            {
                auto data = randomSession (make, 6);
                State s;
                for (std::size_t v = 0; v < s.values.size(); ++v)
                    if (params::isInPreset (params::table()[v]))
                        s.values[v] = data.values[v];
                s.routes = data.routes;
                names.push_back ("sound " + juce::String (i));
                folder.getChildFile (names.back() + ".polypreset").replaceWithText (presets::toXmlText (s.values, s.routes));
                sounds.push_back (s);
            }
        }
        ~Presets()  { folder.deleteRecursively(); }
    };

    struct HistoryResult { long long actions = 0; int differences = 0, longest = 0, hostChanges = 0, undos = 0, loads = 0, steps = 0; };

    HistoryResult runSequences (int sequences, std::uint64_t seed, bool withHost)
    {
        PatchMaker make (seed);
        Presets files (make);
        HistoryResult result;
        Host h;
        auto& plugin = *h.plugin;
        plugin.setPresetFolder (files.folder);
        juce::MemoryBlock fresh;
        plugin.getStateInformation (fresh);
        // A few controls, so that actions on the same control meet often.
        std::vector<int> busy { indexOf ("l1_svf_cutoff"), indexOf ("l1_osc1_wave"), indexOf ("l1_unison"),
                                indexOf ("global_output_level"), SynthProcessor::routeDepthParameter (0),
                                SynthProcessor::routeDepthParameter (1) };

        for (int sequence = 0; sequence < sequences; ++sequence)
        {
            plugin.setStateInformation (fresh.getData(), static_cast<int> (fresh.getSize()));
            Model model;
            double clock = 10.0;
            // Every 50th sequence is mostly separate edits, to pass the 100-step limit.
            const bool long_ = sequence % 50 == 0;
            const int length = long_ ? 200 : 1 + make.pick (200);
            for (int a = 0; a < length; ++a)
            {
                const State before = model.now;
                const int kind = long_ && make.chance (85) ? 0 : make.pick (100);
                const int index = make.chance (75) ? busy[static_cast<std::size_t> (make.pick (static_cast<int> (busy.size())))]
                                                   : make.pick (params::count);
                const auto i = static_cast<std::size_t> (index);
                const auto& info = params::table()[i];
                const float position = make.chance (15) ? params::toNormalised (info, model.now.values[i])   // no change
                                                        : static_cast<float> (make.between (0.0f, 1.0f));
                const float target = position == params::toNormalised (info, model.now.values[i])
                                         ? model.now.values[i] : params::fromNormalised (info, position);
                const int slot = make.pick (4);
                const auto slotIndex = static_cast<std::size_t> (slot);
                const auto depth = static_cast<std::size_t> (SynthProcessor::routeDepthParameter (slot));
                if (kind < 18)
                {   // one whole edit: a typed value, a switch, a double-click, or a drag
                    if (make.chance (50))
                        plugin.editParameter (index, position);
                    else
                    {
                        plugin.beginEdit (index);
                        // Undo and redo do nothing during a drag.
                        if (make.chance (20))
                            result.differences += plugin.undo() || plugin.redo() ? 1 : 0;
                        plugin.continueEdit (index, 0.25f);
                        plugin.continueEdit (index, position);
                        plugin.endEdit (index);
                    }
                    model.now.values[i] = plugin.parameter (index).plainValue();
                    result.differences += std::abs (model.now.values[i] - target) <= 1.0e-3f * (1.0f + std::abs (target)) ? 0 : 1;
                    model.record (before, false);
                }
                else if (kind < 36)
                {   // wheel notches or arrow keys
                    clock += make.chance (60) ? 0.1 : (make.chance (50) ? 0.499 : 0.7);
                    plugin.editParameter (index, position, true, clock);
                    model.now.values[i] = plugin.parameter (index).plainValue();
                    model.notch (before, index, clock);
                }
                else if (kind < 44)
                {
                    const auto next = randomRoute (make);
                    if (plugin.addRoute (slot, next))
                    {
                        model.now.routes[0][slotIndex] = next;
                        model.now.values[depth] = 0.0f;
                        model.record (before, false);
                    }
                    else result.differences += before.routes[0][slotIndex].isUsed() ? 0 : 1;
                }
                else if (kind < 48)
                {
                    const auto next = randomRoute (make);
                    if (plugin.changeRoute (slot, next))
                    {
                        model.now.routes[0][slotIndex] = next;
                        model.record (before, false);
                    }
                }
                else if (kind < 53)
                {
                    if (plugin.removeRoute (slot))
                    {
                        model.now.routes[0][slotIndex] = {};
                        model.now.values[depth] = 0.0f;
                        model.record (before, false);
                    }
                    else result.differences += before.routes[0][slotIndex].isUsed() ? 1 : 0;
                }
                else if (kind < 59)
                {   // load a preset, or Init
                    const int which = make.pick (5);
                    ++result.loads;
                    if (which == 4)
                    {
                        plugin.initPatch();
                        for (std::size_t v = 0; v < model.now.values.size(); ++v)
                            if (params::isInPreset (params::table()[v]))
                                model.now.values[v] = params::table()[v].defaultValue;
                        model.now.routes = {};
                        model.now.name.clear();
                    }
                    else
                    {
                        const auto& sound = files.sounds[static_cast<std::size_t> (which)];
                        result.differences += plugin.loadPreset (files.names[static_cast<std::size_t> (which)]) ? 0 : 1;
                        for (std::size_t v = 0; v < model.now.values.size(); ++v)
                            if (params::isInPreset (params::table()[v]))
                                model.now.values[v] = sound.values[v];
                        model.now.routes = sound.routes;
                        model.now.name = files.names[static_cast<std::size_t> (which)].toStdString();
                    }
                    model.now.compared = true;
                    model.now.reference = which == 4 ? defaultValues() : files.sounds[static_cast<std::size_t> (which)].values;
                    model.now.referenceRoutes = model.now.routes;
                    model.record (before, true);
                }
                else if (kind < 72 && withHost)
                {   // the host: automation or its own controls. No step.
                    const int steps = plugin.canUndo() ? 1 : 0;
                    plugin.parameter (index).setValueNotifyingHost (static_cast<float> (make.between (0.0f, 1.0f)));
                    result.differences += (plugin.canUndo() ? 1 : 0) == steps ? 0 : 1;
                    model.now.values[i] = plugin.parameter (index).plainValue();
                    ++result.hostChanges;
                }
                else if (kind < 90)
                {
                    result.differences += plugin.undo() == model.step (false) ? 0 : 1;
                    ++result.undos;
                }
                else
                    result.differences += plugin.redo() == model.step (true) ? 0 : 1;

                // The same state after every action.
                bool same = plugin.currentValues() == model.now.values && plugin.routeTable() == model.now.routes
                            && plugin.presetName() == juce::String (model.now.name)
                            && plugin.presetModified() == model.now.modified()
                            && plugin.canUndo() == ! model.done.empty() && plugin.canRedo() == ! model.undone.empty();
                if (! same)
                {
                    if (++result.differences <= 3)
                        std::printf ("  differs in sequence %d at action %d (kind %d)\n", sequence, a, kind);
                    break;
                }
                ++result.actions;
            }
            // The number of steps, and never more than 100.
            result.longest = std::max (result.longest, static_cast<int> (model.done.size()));
            int count = 0;
            while (count <= 200 && plugin.undo())
                ++count;
            result.differences += count == static_cast<int> (model.done.size()) && count <= 100 ? 0 : 1;
            result.steps += count;
        }
        return result;
    }
}

TEST_CASE (q12_undo_matches_a_simple_model)
{
    const int sequences = quick ? 1000 : 10000;
    const auto r = runSequences (sequences, 3012, false);
    std::printf ("  %d sequences, %lld actions (%d undos, %d preset loads and Inits): %d differences; "
                 "longest history %d steps\n", sequences, r.actions, r.undos, r.loads, r.differences, r.longest);
    CHECK (r.differences == 0);
    CHECK (r.longest == 100);
}

TEST_CASE (q13_host_changes_make_no_steps_and_undo_changes_only_its_own_items)
{
    const int sequences = quick ? 200 : 2000;
    const auto r = runSequences (sequences, 3013, true);
    std::printf ("  %d sequences, %lld actions with %d host changes mixed in: %d differences\n",
                 sequences, r.actions, r.hostChanges, r.differences);
    CHECK (r.differences == 0);
    CHECK (r.hostChanges > 1000);

    // A drag that a project load interrupts records nothing.
    Host h;
    juce::MemoryBlock project;
    h.plugin->getStateInformation (project);
    h.plugin->beginEdit (indexOf ("l1_svf_cutoff"));
    h.plugin->continueEdit (indexOf ("l1_svf_cutoff"), 0.2f);
    h.plugin->setStateInformation (project.getData(), static_cast<int> (project.getSize()));
    h.plugin->continueEdit (indexOf ("l1_svf_cutoff"), 0.3f);
    h.plugin->endEdit (indexOf ("l1_svf_cutoff"));
    CHECK (! h.plugin->canUndo());
    // And the history works again afterwards.
    h.plugin->editParameter (indexOf ("l1_svf_cutoff"), 0.7f);
    CHECK (h.plugin->canUndo() && h.plugin->undoName() == "L1 SVF Cutoff");
}

int main (int argc, char** argv)
{
    quick = argc > 1 && std::string (argv[1]) == "quick";
    return testing_::runAll();
}
