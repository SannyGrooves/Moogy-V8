// Phase 24, F22, through the processor (docs/PHASE_22_24_PLAN.md): the pad's sources, the
// wheels and MIDI CC learn. No host, no hardware controller and no listening: what the
// processor does with made-up MIDI. The screen is tested in EditorTests.cpp.
#include "PluginRig.h"
#include "TestHarness.h"
#include "synth/SynthEngine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <thread>

using namespace testutil;
using namespace synth;
namespace cc = synth::controllers;

namespace
{
    constexpr int cutoffController = 74;

    // The usable controller numbers, worked out here from the plan's list of reserved ones.
    bool planReserves (int number)
    {
        return number == 0 || number == 32 || number == 1 || number == 6 || number == 38 || number == 64
               || (number >= 96 && number <= 101) || number >= 120;
    }

    void learn (Host& h, const char* id, int channel, int number, int value = 64)
    {
        h.plugin->startLearn (indexOf (id));
        h.midi (0xB0 + channel - 1, number, value);
        h.plugin->deliverControllerChanges();
    }

    float plain (Host& h, const std::string& id)          { return h.param (id).plainValue(); }

    // The value the plan gives for a 7-bit controller value.
    float planValue (const char* id, int value)
    {
        const auto& info = params::table()[static_cast<std::size_t> (indexOf (id))];
        const double position = value <= 0 ? 0.0 : value >= 127 ? 1.0
                                : value <= 64 ? value / 128.0 : 0.5 + (value - 64) / 126.0;
        return params::fromNormalised (info, static_cast<float> (position));
    }

    juce::MidiBuffer one (int status, int a, int b, int at)
    {
        juce::MidiBuffer m;
        const juce::uint8 d[3] { static_cast<juce::uint8> (status), static_cast<juce::uint8> (a), static_cast<juce::uint8> (b) };
        m.addEvent (d, 3, at);
        return m;
    }

    void add (juce::MidiBuffer& m, int status, int a, int b, int at)
    {
        const juce::uint8 d[3] { static_cast<juce::uint8> (status), static_cast<juce::uint8> (a), static_cast<juce::uint8> (b) };
        m.addEvent (d, 3, at);
    }

    std::size_t firstDifference (const std::vector<float>& a, const std::vector<float>& b)
    {
        for (std::size_t i = 0; i < std::min (a.size(), b.size()); ++i)
            if (a[i] != b[i])
                return i;
        return std::min (a.size(), b.size());
    }

    // A sound that holds steady, whose level and filter a controller can move.
    void steadySound (Host& h)
    {
        h.set ("l1_env1_attack", 0.001f);
        h.set ("l1_env1_sustain", 100.0f);
        h.set ("l1_ladder_cutoff", 900.0f);
    }

    struct Seen final : juce::AudioProcessorParameter::Listener
    {
        int values = 0, gestures = 0;
        float last = -1.0f;
        void parameterValueChanged (int, float v) override         { ++values; last = v; }
        void parameterGestureChanged (int, bool) override          { ++gestures; }
    };
}

// ---------------------------------------------------------------- C02: the pad's sources

TEST_CASE (c02_the_pad_moves_only_what_routes_take_from_it)
{
    for (const auto source : { ModSource::padX, ModSource::padY })
    {
        const char* control = source == ModSource::padX ? "global_xy_x" : "global_xy_y";
        const auto render = [&] (bool routed, float pad)
        {
            Host h (48000.0);
            steadySound (h);
            if (routed)
                CHECK (h.plugin->addRoute (0, { source, ModDest::ladderCutoff, ModSource::none }, 0, 60.0f));
            h.set (control, pad);
            h.process (64);
            h.on (45);
            h.seconds (0.5);
            return h.left;
        };
        const auto plainSound = render (false, 0.0f);
        CHECK (sameBits (render (true, 0.0f), plainSound));       // centred: bit for bit
        CHECK (sameBits (render (false, 80.0f), plainSound));     // no route: nothing
        const auto up = render (true, 80.0f), down = render (true, -80.0f);
        CHECK (! sameBits (up, plainSound));
        CHECK (! sameBits (down, plainSound));
        CHECK (! sameBits (up, down));

        // The same as the engine driven directly.
        Host h (48000.0);
        steadySound (h);
        CHECK (h.plugin->addRoute (0, { source, ModDest::ladderCutoff, ModSource::none }, 0, 60.0f));
        h.set (control, 80.0f);
        AudioSession routes;
        routes.routes = h.plugin->routeTable();
        routes.voicePool = h.plugin->voicePool();
        const auto sine = WaveTable::build (sineWave());
        routes.tables.fill (sine.get());
        Patch patch;
        buildPatch (patch, params::table(), h.plugin->currentValues(), routes);
        auto engine = std::make_unique<SynthEngine>();
        SynthEngine::Options options;
        options.fixedLatencySamples = 18;
        engine->prepare (48000.0, options);
        engine->setHostTransport (false, 120.0, false, false, 0.0);
        engine->setPatch (patch);
        std::vector<float> left (24000), right (24000);
        const std::uint8_t on[3] { 0x90, 45, 100 };
        engine->handleMidi (on, 3);
        engine->render (left.data(), right.data(), 24000);
        h.process (24000, one (0x90, 45, 100, 0));
        CHECK (sameBits (h.left, left) && sameBits (h.right, right));
    }
}

// ---------------------------------------------------------------- C03: the wheels

TEST_CASE (c03_the_wheels_are_the_midi_wheels_at_the_start_of_the_block)
{
    const auto prepare = [] (Host& h)
    {
        steadySound (h);
        CHECK (h.plugin->addRoute (0, { ModSource::modWheel, ModDest::ladderCutoff, ModSource::none }, 0, 70.0f));
        h.process (64);
        h.on (45);
        h.seconds (0.1);
    };
    PatchMaker make (303);
    int different = 0, moved = 0;
    for (int trial = 0; trial < 40; ++trial)
    {
        Host screenHost (48000.0), midiHost (48000.0);
        prepare (screenHost);
        prepare (midiHost);
        for (int block = 0; block < 20; ++block)
        {
            juce::MidiBuffer midi;
            if (make.chance (50))
            {
                const float bend = make.between (-1.0f, 1.0f);
                // More than one move before a block: the newest is used.
                screenHost.plugin->setPitchWheel (make.between (-1.0f, 1.0f));
                screenHost.plugin->setPitchWheel (bend);
                const int raw = 8192 + static_cast<int> (std::lround (static_cast<double> (bend) * (bend < 0.0f ? 8192.0 : 8191.0)));
                add (midi, 0xE0, raw & 127, raw >> 7, 0);
                ++moved;
            }
            if (make.chance (50))
            {
                const float mod = make.between (0.0f, 1.0f);
                screenHost.plugin->setModWheel (mod);
                add (midi, 0xB0, 1, static_cast<int> (std::lround (static_cast<double> (mod) * 127.0)), 0);
                ++moved;
            }
            screenHost.process (200);
            midiHost.process (200, midi);
        }
        different += sameBits (screenHost.left, midiHost.left) && sameBits (screenHost.right, midiHost.right) ? 0 : 1;
    }
    std::printf ("  40 runs, %d wheel moves: %d differ from the same MIDI\n", moved, different);
    CHECK (different == 0);

    // The ends and the centre are exact.
    Host h (48000.0);
    prepare (h);
    const auto shown = [&h]
    {
        h.plugin->setDisplayState (true, 0);
        h.seconds (0.1);
        DisplaySnapshot picture {};
        CHECK (h.plugin->readDisplay (picture));
        return picture;
    };
    h.plugin->setPitchWheel (1.0f);
    h.plugin->setModWheel (1.0f);
    CHECK (shown().pitchBend == 1.0f && shown().modWheel == 1.0f);
    h.plugin->setPitchWheel (-1.0f);
    CHECK (shown().pitchBend == -1.0f);
    h.plugin->setPitchWheel (0.0f);
    h.plugin->setModWheel (0.0f);
    CHECK (shown().pitchBend == 0.0f && shown().modWheel == 0.0f);
    // The last mover wins: MIDI after the screen, then the screen after MIDI.
    h.midi (0xB0, 1, 127);
    CHECK (shown().modWheel == 1.0f);
    h.plugin->setModWheel (0.0f);
    CHECK (shown().modWheel == 0.0f);
    // A move made while bypassed is thrown away.
    h.plugin->setModWheel (1.0f);
    h.process (256, {}, true);
    CHECK (shown().modWheel == 0.0f);
    // Bad numbers do nothing harmful.
    h.plugin->setPitchWheel (std::nanf (""));
    h.plugin->setModWheel (50.0f);
    CHECK (shown().pitchBend == 0.0f && shown().modWheel == 1.0f);
    // Not an undo step.
    CHECK (h.plugin->undoName() == "Add route" || h.plugin->canUndo());
}

TEST_CASE (c03_wheels_moved_from_another_thread)
{
    Host h (48000.0);
    h.on (45);
    std::atomic<bool> stop { false };
    std::thread screen ([&]
    {
        PatchMaker make (3030);
        while (! stop.load())
        {
            h.plugin->setPitchWheel (make.between (-1.0f, 1.0f));
            h.plugin->setModWheel (make.between (0.0f, 1.0f));
            std::this_thread::sleep_for (std::chrono::microseconds (50));
        }
    });
    for (int i = 0; i < 1500; ++i)
        h.process (64);
    stop = true;
    screen.join();
    CHECK (std::all_of (h.left.begin(), h.left.end(), [] (float v) { return std::isfinite (v) && std::abs (v) <= 1.0f; }));
}

// ---------------------------------------------------------------- C04: learning

TEST_CASE (c04_only_eligible_messages_are_learned)
{
    int learned = 0, refused = 0;
    for (int number = 0; number < 128; ++number)
    {
        CHECK (cc::isReserved (number) == planReserves (number));
        Host h (48000.0);
        h.process (64);
        h.plugin->startLearn (indexOf ("l1_ladder_cutoff"));
        h.midi (0xB0 + 4, number, 100);
        h.plugin->deliverControllerChanges();
        const auto table = h.plugin->controllerMappings();
        if (planReserves (number))
        {
            ++refused;
            CHECK (table.count == 0);
            CHECK (h.plugin->learnTarget() == indexOf ("l1_ladder_cutoff"));      // still waiting
        }
        else
        {
            ++learned;
            CHECK (table.count == 1 && table.items[0].channel == 5 && table.items[0].controller == number);
            CHECK (h.plugin->learnTarget() == -1);
        }
    }
    std::printf ("  128 controller numbers: %d learned, %d reserved\n", learned, refused);

    // Anything that is not a Control Change is ignored, and still plays.
    Host h (48000.0);
    h.process (64);
    h.plugin->startLearn (indexOf ("l1_ladder_cutoff"));
    h.on (60);
    h.midi (0xE0, 0, 90);
    h.midi (0xD0, 40, 0);
    h.midi (0xA0, 60, 40);
    h.plugin->deliverControllerChanges();
    CHECK (h.plugin->controllerMappings().count == 0 && h.plugin->learnTarget() >= 0);
    CHECK (h.plugin->engineForTests().activeVoiceCount() > 0);
    // A cancelled learn takes nothing.
    h.plugin->cancelLearn();
    h.midi (0xB0, 20, 90);
    h.plugin->deliverControllerChanges();
    CHECK (h.plugin->controllerMappings().count == 0);
    // Of two messages before the screen looks, the first is the one learned.
    h.plugin->startLearn (indexOf ("l1_ladder_cutoff"));
    juce::MidiBuffer both = one (0xB0, 21, 10, 0);
    add (both, 0xB0, 22, 10, 5);
    h.process (64, both);
    h.plugin->deliverControllerChanges();
    CHECK (h.plugin->controllerMappings().count == 1 && h.plugin->controllerMappings().items[0].controller == 21);
    // The teaching message moves nothing.
    CHECK (plain (h, "l1_ladder_cutoff") == params::table()[static_cast<std::size_t> (indexOf ("l1_ladder_cutoff"))].defaultValue);

    // Only the learned channel moves the control.
    h.midi (0xB1, 21, 0);
    CHECK (plain (h, "l1_ladder_cutoff") != planValue ("l1_ladder_cutoff", 0));
    h.midi (0xB0, 21, 0);
    CHECK (plain (h, "l1_ladder_cutoff") == planValue ("l1_ladder_cutoff", 0));
    h.midi (0xB0, 21, 127);
    CHECK (plain (h, "l1_ladder_cutoff") == planValue ("l1_ladder_cutoff", 127));

    // 0 is the bottom, 64 the exact middle, 127 the top, for every value.
    learn (h, "l1_pan", 1, 30);
    int off = 0;
    for (int v = 0; v < 128; ++v)
    {
        h.midi (0xB0, 30, v);
        off += plain (h, "l1_pan") == planValue ("l1_pan", v) ? 0 : 1;
    }
    CHECK (off == 0);
    h.midi (0xB0, 30, 0);
    CHECK (plain (h, "l1_pan") == -100.0f);
    h.midi (0xB0, 30, 64);
    CHECK (plain (h, "l1_pan") == 0.0f);
    h.midi (0xB0, 30, 127);
    CHECK (plain (h, "l1_pan") == 100.0f);
    // A control with choices takes them over the same travel.
    learn (h, "l1_osc1_wave", 1, 31);
    h.midi (0xB0, 31, 0);
    CHECK (plain (h, "l1_osc1_wave") == 0.0f);
    h.midi (0xB0, 31, 127);
    CHECK (plain (h, "l1_osc1_wave") == 2.0f);

    // Bypassed: neither learn nor a mapping.
    const float before = plain (h, "l1_pan");
    h.process (64, one (0xB0, 30, 0, 0), true);
    CHECK (plain (h, "l1_pan") == before);
    h.plugin->startLearn (indexOf ("global_reverb_mix"));
    h.process (64, one (0xB0, 55, 9, 0), true);
    h.plugin->deliverControllerChanges();
    CHECK (h.plugin->learnTarget() == indexOf ("global_reverb_mix"));
}

TEST_CASE (c04_a_mapped_controller_does_nothing_else_and_reserved_ones_keep_their_meaning)
{
    // A mapped controller that the engine would otherwise not use, and one it would not see.
    Host h (48000.0);
    h.process (64);
    learn (h, "l1_pan", 1, 20);
    h.on (60);
    h.midi (0xB0, 64, 127);                                  // sustain still works while mapped controls exist
    h.off (60);
    h.seconds (1.0);
    CHECK (h.plugin->engineForTests().activeVoiceCount() == 1);
    h.midi (0xB0, 64, 0);
    h.seconds (1.0);
    CHECK (h.plugin->engineForTests().activeVoiceCount() == 0);
    h.plugin->startLearn (indexOf ("l1_pan"));
    h.on (62);
    h.midi (0xB0, 123, 0);                                   // all notes off, while learning
    h.seconds (1.0);
    CHECK (h.plugin->engineForTests().activeVoiceCount() == 0);
    CHECK (h.plugin->learnTarget() == indexOf ("l1_pan"));
}

// ---------------------------------------------------------------- C05: conflicts and 64

TEST_CASE (c05_conflicts_and_the_limit_against_a_model)
{
    Host h (48000.0);
    PatchMaker make (505);
    // The model: control -> (channel, number), kept in the order they were made.
    std::vector<cc::Mapping> model;
    int added = 0, unchanged = 0, full = 0, invalid = 0, replaced = 0, differences = 0;
    for (int step = 0; step < 10000; ++step)
    {
        if (make.chance (2) && ! model.empty())
        {
            const int at = make.pick (static_cast<int> (model.size()));
            CHECK (h.plugin->removeMapping (model[static_cast<std::size_t> (at)].parameter));
            model.erase (model.begin() + at);
        }
        if (make.chance (1) && make.chance (20))
        {
            h.plugin->clearMappings();
            model.clear();
        }
        const cc::Mapping m { 1 + make.pick (make.chance (80) ? 3 : 16), make.pick (132) - 2,
                              make.chance (2) ? -1 : make.pick (make.chance (80) ? 90 : params::count) };
        const bool bad = m.controller < 0 || m.controller > 127 || planReserves (m.controller) || m.parameter < 0;
        cc::AddOutcome expected = cc::AddOutcome::added;
        if (bad)
            expected = cc::AddOutcome::invalid;
        else if (std::find (model.begin(), model.end(), m) != model.end())
            expected = cc::AddOutcome::unchanged;
        else
        {
            std::vector<cc::Mapping> next;
            for (const auto& old : model)
                if (! (old.parameter == m.parameter || (old.channel == m.channel && old.controller == m.controller)))
                    next.push_back (old);
            if (next.size() >= 64)
                expected = cc::AddOutcome::full;
            else
            {
                replaced += next.size() < model.size() ? 1 : 0;
                next.push_back (m);
                model = std::move (next);
            }
        }
        const auto result = h.plugin->addMapping (m);
        differences += result.outcome == expected ? 0 : 1;
        const auto table = h.plugin->controllerMappings();
        bool same = table.count == static_cast<int> (model.size());
        for (std::size_t i = 0; same && i < model.size(); ++i)
            same = table.items[i] == model[i];
        differences += same ? 0 : 1;
        added += expected == cc::AddOutcome::added ? 1 : 0;
        unchanged += expected == cc::AddOutcome::unchanged ? 1 : 0;
        full += expected == cc::AddOutcome::full ? 1 : 0;
        invalid += expected == cc::AddOutcome::invalid ? 1 : 0;
    }
    std::printf ("  10000 learns: %d added (%d replaced something), %d unchanged, %d refused as full, %d invalid; "
                 "%d differences from the model\n", added, replaced, unchanged, full, invalid, differences);
    CHECK (differences == 0);
    CHECK (full > 0 && replaced > 0 && invalid > 0 && unchanged > 0);

    // What the screen is told.
    h.plugin->clearMappings();
    h.plugin->addMapping ({ 1, 20, indexOf ("l1_pan") });
    CHECK (h.plugin->controllerReport() == "CC 20 on channel 1 now moves L1 Pan.");
    h.plugin->addMapping ({ 1, 20, indexOf ("l1_level") });
    CHECK (h.plugin->controllerReport() == "CC 20 on channel 1 now moves L1 Level. It no longer moves L1 Pan.");
    h.plugin->addMapping ({ 2, 21, indexOf ("l1_level") });
    CHECK (h.plugin->controllerReport() == "CC 21 on channel 2 now moves L1 Level. L1 Level no longer follows CC 20 on channel 1.");
    h.plugin->clearMappings();
    for (int i = 0; i < 64; ++i)
        h.plugin->addMapping ({ 1 + i / 16, 40 + i % 16, i });
    h.plugin->addMapping ({ 16, 90, 100 });
    CHECK (h.plugin->controllerReport() == "All 64 mappings are in use. Remove one first.");
    CHECK (h.plugin->controllerMappings().count == 64);
}

// ---------------------------------------------------------------- C06: what is saved

TEST_CASE (c06_mappings_are_saved_with_the_project_and_nothing_else_touches_them)
{
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getNonexistentChildFile ("polysynth-controller-test", {});
    Host a (48000.0);
    a.plugin->setPresetFolder (folder);
    a.process (64);
    const char* const ids[] = { "l1_ladder_cutoff", "global_xy_x", "l3_delay_mix", "global_tempo" };
    for (int i = 0; i < 4; ++i)
        learn (a, ids[i], 1 + i * 5, 20 + i);
    const auto mappings = a.plugin->controllerMappings();
    CHECK (mappings.count == 4);
    juce::MemoryBlock bytes;
    a.plugin->getStateInformation (bytes);

    Host b (48000.0);
    b.plugin->addMapping ({ 9, 90, indexOf ("l2_pan") });     // replaced by the load
    b.plugin->setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
    CHECK (b.plugin->controllerMappings() == mappings);
    CHECK (b.plugin->loadMessage().isEmpty());
    b.midi (0xB5, 21, 127);
    CHECK (plain (b, "global_xy_x") == 100.0f);

    // Presets, Init, factory sounds, starters, undo and redo leave them alone.
    CHECK (a.plugin->savePreset ("Kept", true) == SynthProcessor::SaveOutcome::saved);
    const auto file = folder.getChildFile ("Kept.polypreset");
    CHECK (file.existsAsFile());
    CHECK (! file.loadFileAsString().containsIgnoreCase ("controller"));
    a.plugin->addMapping ({ 3, 33, indexOf ("l1_pan") });
    const auto five = a.plugin->controllerMappings();
    a.plugin->initPatch();
    CHECK (a.plugin->controllerMappings() == five);
    CHECK (a.plugin->loadPreset ("Kept"));
    CHECK (a.plugin->controllerMappings() == five);
    CHECK (a.plugin->loadFactory (factory::sounds().front().id));
    CHECK (a.plugin->controllerMappings() == five);
    CHECK (a.plugin->loadStarter (factory::Kind::bass));
    CHECK (a.plugin->controllerMappings() == five);
    while (a.plugin->undo()) {}
    CHECK (a.plugin->controllerMappings() == five);
    while (a.plugin->redo()) {}
    CHECK (a.plugin->controllerMappings() == five);

    // A project with none, and a format 2 project, leave none.
    Host c (48000.0);
    juce::MemoryBlock empty;
    c.plugin->getStateInformation (empty);
    b.plugin->setStateInformation (empty.getData(), static_cast<int> (empty.getSize()));
    CHECK (b.plugin->controllerMappings().count == 0);
    const juce::File old (juce::String (SYNTH_FIXTURES) + "/phase21/phase21-01.session");
    juce::MemoryBlock oldBytes;
    CHECK (old.loadFileAsData (oldBytes));
    b.plugin->addMapping ({ 1, 20, 0 });
    b.plugin->setStateInformation (oldBytes.getData(), static_cast<int> (oldBytes.getSize()));
    CHECK (b.plugin->controllerMappings().count == 0);
    folder.deleteRecursively();
}

TEST_CASE (c06_bad_saved_mappings_are_skipped_with_a_message)
{
    Host a (48000.0);
    a.plugin->addMapping ({ 2, 74, indexOf ("l1_ladder_cutoff") });
    juce::MemoryBlock bytes;
    a.plugin->getStateInformation (bytes);
    session::Data data;
    {
        const auto result = session::read (bytes.getData(), static_cast<int> (bytes.getSize()));
        CHECK (result.status == session::Status::loaded);
        data = result.data;
    }
    const auto xml = session::toXmlText (data);
    CHECK (xml.contains ("<Controllers>"));
    // The saved block around the text: a magic number, the length, the text and a zero.
    const auto wrapped = [] (const juce::String& text)
    {
        juce::MemoryBlock block;
        {
            juce::MemoryOutputStream out (block, false);
            out.writeInt (0x21324356);
            out.writeInt (static_cast<int> (text.getNumBytesAsUTF8()));
            out.write (text.toRawUTF8(), text.getNumBytesAsUTF8());
            out.writeByte (0);
        }
        return block;
    };
    const auto load = [&] (const juce::String& entries, int wanted, int skipped)
    {
        auto changed = xml.upToFirstOccurrenceOf ("<Controllers>", false, false) + "<Controllers>" + entries
                       + xml.fromFirstOccurrenceOf ("</Controllers>", true, false);
        const auto block = wrapped (changed);
        const auto result = session::read (block.getData(), static_cast<int> (block.getSize()));
        const bool ok = result.status == session::Status::loaded && result.data.controls.count == wanted
                        && result.skippedMappings == skipped;
        if (! ok)
            std::printf ("  %s: status %d (%s), %d mappings, %d skipped\n", entries.substring (0, 200).toRawUTF8(),
                         static_cast<int> (result.status), result.reason.toRawUTF8(), result.data.controls.count,
                         result.skippedMappings);
        CHECK (ok);
        return block;
    };
    const juce::String good = "<Map channel=\"1\" cc=\"20\" param=\"l1_pan\"/>";
    load (good, 1, 0);
    for (const char* bad : { "<Map channel=\"0\" cc=\"20\" param=\"l1_pan\"/>",
                             "<Map channel=\"17\" cc=\"20\" param=\"l1_pan\"/>",
                             "<Map channel=\"1\" cc=\"64\" param=\"l1_pan\"/>",
                             "<Map channel=\"1\" cc=\"128\" param=\"l1_pan\"/>",
                             "<Map channel=\"1\" cc=\"-1\" param=\"l1_pan\"/>",
                             "<Map channel=\"1\" cc=\"2x\" param=\"l1_pan\"/>",
                             "<Map channel=\"1\" cc=\"99999999999999999999\" param=\"l1_pan\"/>",
                             "<Map channel=\"1\" cc=\"20\" param=\"no_such_control\"/>",
                             "<Map channel=\"1\" cc=\"20\"/>",
                             "<Map/>",
                             "<Other/>" })
        load (juce::String (bad) + "<Map channel=\"3\" cc=\"22\" param=\"l1_level\"/>", 1, 1);
    // Repeats: the same controller, or the same control, a second time.
    load (good + "<Map channel=\"1\" cc=\"20\" param=\"l1_level\"/>", 1, 1);
    load (good + "<Map channel=\"2\" cc=\"21\" param=\"l1_pan\"/>", 1, 1);
    // More than 64.
    juce::String many;
    for (int i = 0; i < 70; ++i)
        many << "<Map channel=\"" << (1 + i / 16) << "\" cc=\"" << (40 + i % 16) << "\" param=\""
             << juce::String (params::table()[static_cast<std::size_t> (i)].id) << "\"/>";
    const auto changed = load (many, 64, 6);
    Host b (48000.0);
    b.plugin->setStateInformation (changed.getData(), static_cast<int> (changed.getSize()));
    CHECK (b.plugin->controllerMappings().count == 64);
    CHECK (b.plugin->loadMessage() == "Loaded the project. 6 controller mappings could not be used and were skipped.");
}

// ---------------------------------------------------------------- C07: timing

TEST_CASE (c07_a_lone_message_acts_at_its_own_sample)
{
    // Level jumps from the middle to the bottom of its range (ramped by the engine). The
    // audio must equal the same run without the message up to that sample, and equal a run
    // where the block is split there and the control is set between the halves.
    PatchMaker make (707);
    int early = 0, differ = 0;
    constexpr int total = 4096;
    for (int trial = 0; trial < 60; ++trial)
    {
        const int at = trial == 0 ? 0 : trial == 1 ? total - 1 : make.pick (total);
        const auto prepare = [] (Host& h)
        {
            steadySound (h);
            h.process (64);
            learn (h, "l1_level", 1, 20);
            h.on (45);
            h.seconds (0.1);
        };
        Host mapped (48000.0), without (48000.0), split (48000.0);
        prepare (mapped);
        prepare (without);
        prepare (split);
        const auto start = mapped.left.size();
        mapped.process (total, one (0xB0, 20, 0, at));
        without.process (total);
        if (at > 0)
            split.process (at);
        split.set ("l1_level", planValue ("l1_level", 0));
        split.process (total - at);
        early += firstDifference (mapped.left, without.left) < start + static_cast<std::size_t> (at) ? 1 : 0;
        differ += sameBits (mapped.left, split.left) && sameBits (mapped.right, split.right) ? 0 : 1;
    }
    std::printf ("  60 positions: %d acted early, %d differ from setting the control at that sample\n", early, differ);
    CHECK (early == 0);
    CHECK (differ == 0);
}

TEST_CASE (c07_dense_messages_wait_at_most_31_samples_and_the_last_value_arrives)
{
    // The same rule written again here: a change happens at the message's sample, or, within
    // 32 samples of the change before it, 32 samples after that change; messages that wait
    // are applied together, the newest value of each control winning.
    PatchMaker make (7070);
    int runs = 0, differ = 0, worstWait = 0, lost = 0;
    for (int trial = 0; trial < 120; ++trial)
    {
        constexpr int total = 3000;
        const auto prepare = [] (Host& h)
        {
            steadySound (h);
            h.process (64);
            learn (h, "l1_level", 1, 20);
            learn (h, "l1_ladder_cutoff", 1, 21);
            h.on (45);
            h.seconds (0.05);
        };
        Host mapped (48000.0), expected (48000.0);
        prepare (mapped);
        prepare (expected);

        struct Event { int at, number, value; };
        std::vector<Event> events;
        const int spread = trial % 3 == 0 ? 4 : trial % 3 == 1 ? 40 : 300;
        for (int at = make.pick (spread); at < total - 100; at += make.pick (spread))
            events.push_back ({ at, 20 + make.pick (2), make.pick (128) });
        if (events.empty())
            continue;

        // The model's changes: when, and what values.
        struct Change { int at; std::map<int, int> values; };
        std::vector<Change> changes;
        std::map<int, int> waiting;
        int since = 0, allowed = 0;
        std::vector<int> arrivals;
        const auto flush = [&] (int before)
        {
            if (waiting.empty())
                return;
            const int due = std::max (allowed, since);
            if (due >= before)
                return;
            changes.push_back ({ due, waiting });
            for (int a : arrivals)
                worstWait = std::max (worstWait, due - a);
            arrivals.clear();
            waiting.clear();
            allowed = due + 32;
        };
        for (const auto& e : events)
        {
            flush (e.at);
            if (waiting.empty())
                since = e.at;
            waiting[e.number] = e.value;
            arrivals.push_back (e.at);
        }
        flush (total);
        lost += waiting.empty() ? 0 : 1;

        // The mapped run, in random blocks.
        std::vector<Midi> midi;
        for (const auto& e : events)
            midi.push_back ({ e.at, 0xB0, e.number, e.value });
        std::vector<int> sizes;
        for (int done = 0; done < total;)
        {
            const int n = std::min (total - done, 1 + make.pick (500));
            sizes.push_back (n);
            done += n;
        }
        std::size_t s = 0;
        mapped.play (midi, total, [&] { return sizes[s++]; });

        // The expected run: the same block edges, plus a split at each change.
        std::size_t next = 0;
        int position = 0, edge = 0;
        std::size_t b = 0;
        while (position < total)
        {
            if (position == edge)
                edge += sizes[b++];
            while (next < changes.size() && changes[next].at == position)
            {
                for (const auto& [number, value] : changes[next].values)
                {
                    const char* id = number == 20 ? "l1_level" : "l1_ladder_cutoff";
                    auto& p = expected.param (id);
                    p.setPlainQuietly (planValue (id, value));
                }
                ++next;
            }
            int until = edge;
            if (next < changes.size())
                until = std::min (until, changes[next].at);
            expected.process (until - position);
            position = until;
        }
        ++runs;
        differ += sameBits (mapped.left, expected.left) && sameBits (mapped.right, expected.right) ? 0 : 1;

        // The last value of each control arrived.
        std::map<int, int> last;
        for (const auto& e : events)
            last[e.number] = e.value;
        mapped.process (64);
        for (const auto& [number, value] : last)
        {
            const char* id = number == 20 ? "l1_level" : "l1_ladder_cutoff";
            lost += plain (mapped, id) == planValue (id, value) ? 0 : 1;
        }
    }
    std::printf ("  %d dense runs: %d differ from the rule, longest wait %d samples, %d last values lost\n",
                 runs, differ, worstWait, lost);
    CHECK (runs >= 100);
    CHECK (differ == 0);
    CHECK (worstWait <= 31);
    CHECK (lost == 0);
}

TEST_CASE (c07_a_change_that_must_wait_carries_into_the_next_block)
{
    Host h (48000.0);
    h.process (64);
    learn (h, "l1_pan", 1, 20);
    juce::MidiBuffer m = one (0xB0, 20, 0, 60);
    add (m, 0xB0, 20, 127, 62);                              // must wait until sample 92
    h.process (64, m);
    CHECK (plain (h, "l1_pan") == -100.0f);
    h.process (16);                                          // ends at 80: still waiting
    CHECK (plain (h, "l1_pan") == -100.0f);
    h.process (0);
    CHECK (plain (h, "l1_pan") == -100.0f);
    h.process (16);                                          // 80 to 96: arrives at 92
    CHECK (plain (h, "l1_pan") == 100.0f);

    // A project load drops a change that is still waiting.
    juce::MemoryBlock bytes;
    h.set ("l1_pan", 25.0f);
    h.plugin->getStateInformation (bytes);
    h.process (64);
    juce::MidiBuffer two = one (0xB0, 20, 0, 60);
    add (two, 0xB0, 20, 127, 62);
    h.process (64, two);
    h.plugin->setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
    h.process (256);
    CHECK (std::abs (plain (h, "l1_pan") - 25.0f) < 1.0e-4f);
    // So does Init.
    h.process (64);
    h.process (64, two);
    h.plugin->initPatch();
    h.process (256);
    CHECK (plain (h, "l1_pan") == 0.0f);
    // Preparing again drops it too.
    h.process (64, two);
    h.prepare (96000.0);
    h.process (256);
    CHECK (plain (h, "l1_pan") == -100.0f);
}

// ---------------------------------------------------------------- C09: telling the host

TEST_CASE (c09_the_host_is_told_the_newest_value_of_each_changed_control)
{
    Host h (48000.0);
    h.process (64);
    learn (h, "l1_pan", 1, 20);
    learn (h, "global_xy_y", 1, 21);
    learn (h, "global_seq_step16_transpose", 1, 22);          // near the end of the list
    Seen pan, pad, step, other;
    h.param ("l1_pan").addListener (&pan);
    h.param ("global_xy_y").addListener (&pad);
    h.param ("global_seq_step16_transpose").addListener (&step);
    h.param ("l1_level").addListener (&other);
    h.plugin->deliverControllerChanges();
    CHECK (pan.values == 0);

    const bool couldUndo = h.plugin->canUndo();
    for (int v = 0; v < 100; ++v)
    {
        h.midi (0xB0, 20, v, 128);
        h.midi (0xB0, 21, 127 - v, 128);
    }
    h.midi (0xB0, 22, 127);
    CHECK (pan.values == 0 && pad.values == 0 && step.values == 0);           // nothing from the audio side
    h.plugin->deliverControllerChanges();
    CHECK (pan.values == 1 && pad.values == 1 && step.values == 1 && other.values == 0);
    CHECK (pan.last == h.param ("l1_pan").getValue());
    CHECK (pad.last == h.param ("global_xy_y").getValue());
    CHECK (step.last == 1.0f);
    CHECK (pan.gestures == 0 && pad.gestures == 0);
    CHECK (h.plugin->canUndo() == couldUndo);
    h.plugin->deliverControllerChanges();
    CHECK (pan.values == 1);
    // A host writing back what it was told changes nothing.
    h.param ("l1_pan").setValue (pan.last);
    CHECK (plain (h, "l1_pan") == planValue ("l1_pan", 99));
    h.param ("l1_pan").removeListener (&pan);
    h.param ("global_xy_y").removeListener (&pad);
    h.param ("global_seq_step16_transpose").removeListener (&step);
    h.param ("l1_level").removeListener (&other);
}

TEST_CASE (c09_mappings_changed_while_audio_runs_on_another_thread)
{
    Host h (48000.0);
    h.on (45);
    std::atomic<bool> stop { false };
    std::thread screen ([&]
    {
        PatchMaker make (909);
        juce::MemoryBlock saved;
        int turn = 0;
        while (! stop.load())
        {
            switch (make.pick (7))
            {
                case 0: h.plugin->startLearn (make.pick (params::count)); break;
                case 1: h.plugin->cancelLearn(); break;
                case 2: h.plugin->addMapping ({ 1 + make.pick (2), 20 + make.pick (8), make.pick (params::count) }); break;
                case 3: h.plugin->removeMapping (make.pick (params::count)); break;
                case 4: if (make.chance (20)) h.plugin->clearMappings(); break;
                case 5: h.plugin->getStateInformation (saved); break;
                case 6: if (saved.getSize() > 0 && make.chance (20))
                            h.plugin->setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
                        break;
                default: break;
            }
            h.plugin->deliverControllerChanges();
            if (++turn % 8 == 0)
                std::this_thread::sleep_for (std::chrono::microseconds (100));
        }
    });
    PatchMaker make (9090);
    for (int i = 0; i < 1500; ++i)
    {
        juce::MidiBuffer m;
        for (int e = 0, at = 0; e < 6; ++e)
        {
            at += make.pick (20);
            add (m, 0xB0 + make.pick (2), 20 + make.pick (8), make.pick (128), std::min (at, 127));
        }
        h.process (128, m);
    }
    stop = true;
    screen.join();
    CHECK (std::all_of (h.left.begin(), h.left.end(), [] (float v) { return std::isfinite (v) && std::abs (v) <= 1.0f; }));
    CHECK (h.plugin->controllerMappings().count <= 64);
}

int main()
{
    const juce::ScopedJuceInitialiser_GUI init;
    return testing_::runAll();
}
