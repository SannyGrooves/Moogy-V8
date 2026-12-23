// P14 (T04 through the plug-in), Linux with glibc only: counts heap calls and mutex locks
// on the audio thread during normal and bypassed processing, while parameters change and
// another thread loads sessions. It cannot see system calls, spin locks, file or network
// access, or unbounded loops. It is not a test in a real host.
//
// JUCE itself delivers VST3 automation on the audio thread through setValueNotifyingHost,
// before processBlock. That is measured separately and reported.
#include "PluginRig.h"
#include "TestHarness.h"
#include "RealtimeWatch.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>

using namespace testutil;
using namespace synth;

namespace
{
    struct Head final : juce::AudioPlayHead
    {
        double bpm = 100.0, quarters = 0.0;
        bool playing = false;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (bpm);
            info.setIsPlaying (playing);
            info.setPpqPosition (quarters);
            return info;
        }
    };

    // MIDI clock, start, continue and stop.
    void clockMessages (PatchMaker& make, juce::MidiBuffer& midi, int samples)
    {
        static const juce::uint8 kinds[] { 0xF8, 0xF8, 0xF8, 0xF8, 0xF8, 0xF8, 0xFA, 0xFB, 0xFC };
        for (int e = make.pick (4); e > 0 && samples > 0; --e)
        {
            const auto status = kinds[make.pick (9)];
            midi.addEvent (&status, 1, make.pick (samples));
        }
    }
}

TEST_CASE (the_counters_work)
{
    std::mutex m;
    juce::CriticalSection juceLock;
    heapCalls = 0;
    lockCalls = 0;
    watching = true;
    void* volatile a = std::malloc (32);
    std::free (a);
    m.lock();
    m.unlock();
    { const juce::ScopedLock lock (juceLock); }
    watching = false;
    CHECK (heapCalls >= 2);
    CHECK (lockCalls >= 2);
}

TEST_CASE (p14_no_heap_calls_or_locks_while_processing)
{
    PatchMaker make (14);
    std::vector<juce::MemoryBlock> blocks (32);
    for (auto& b : blocks)
        session::write (randomSession (make, 64), b);

    long watched = 0, bypassedBlocks = 0, loads = 0;
    heapCalls = 0;
    lockCalls = 0;
    for (double rate : { 44100.0, 96000.0, 192000.0 })
        for (bool offline : { false, true })
        {
            auto p = std::make_unique<SynthProcessor>();
            Head head;
            p->setPlayHead (&head);
            p->setOfflineFourTimes (offline);
            p->setNonRealtime (offline);
            p->setRateAndBufferSizeDetails (rate, 512);
            p->prepareToPlay (rate, 512);
            std::atomic<bool> done { false };
            std::atomic<long> turn { 0 };
            std::thread loader ([&]                       // loads sessions and moves controls
            {
                PatchMaker other (99);
                while (! done.load())
                {
                    const auto& b = blocks[static_cast<std::size_t> (other.pick (32))];
                    p->setStateInformation (b.getData(), static_cast<int> (b.getSize()));
                    ++loads;
                    for (int c = 0; c < 20; ++c)
                        p->parameter (other.pick (params::count)).setValueNotifyingHost (other.between (0.0f, 1.0f));
                    p->setVoicePool (8 << other.pick (3));
                    p->setDisplayState (other.chance (80), other.pick (numLayers));
                    DisplaySnapshot picture;
                    p->readDisplay (picture);
                    p->releaseRetiredWaves();
                    const long seen = turn.load();
                    while (! done.load() && turn.load() == seen)
                        std::this_thread::yield();
                }
            });
            juce::AudioBuffer<float> audio (2, 4096);
            for (int block = 0; block < 700; ++block)
            {
                juce::MidiBuffer midi;
                midi.ensureSize (4096);
                const int n = block % 50 == 0 ? 4096 : make.pick (300);
                for (int e = make.pick (10); e > 0; --e)
                {
                    std::uint8_t d[3];
                    make.midi (d);
                    midi.addEvent (d, (d[0] & 0xF0) == 0xD0 ? 2 : 3, n > 0 ? make.pick (n) : 0);
                }
                juce::AudioBuffer<float> view (audio.getArrayOfWritePointers(), 2, n);
                const bool bypass = block % 90 >= 85;
                head.bpm = make.between (20.0f, 300.0f);
                head.playing = block % 40 < 30;
                head.quarters = block % 130 == 0 ? make.between (0.0f, 64.0f) : head.quarters + n / rate * head.bpm / 60.0;
                clockMessages (make, midi, n);
                watching = true;
                if (bypass) p->processBlockBypassed (view, midi);
                else p->processBlock (view, midi);
                watching = false;
                ++watched;
                bypassedBlocks += bypass ? 1 : 0;
                turn.fetch_add (1);
            }
            done = true;
            loader.join();
        }
    std::printf ("  %ld watched blocks (%ld bypassed) while another thread loaded %ld sessions: "
                 "%ld heap calls, %ld mutex locks\n", watched, bypassedBlocks, loads, heapCalls.load(), lockCalls.load());
    CHECK (heapCalls == 0);
    CHECK (lockCalls == 0);
}

// Q17: the same counters while another thread edits routes, loads presets, uses Init,
// undoes and redoes, so that sound switches happen on the audio thread.
TEST_CASE (q17_no_heap_calls_or_locks_during_route_edits_and_sound_switches)
{
    const auto folder = juce::File::createTempFile ("q17");
    juce::Array<juce::File> files;
    {
        SynthProcessor maker;
        maker.setPresetFolder (folder);
        PatchMaker make (170);
        for (int k = 0; k < 16; ++k)
        {
            load (maker, randomSession (make, k == 0 ? 64 : 24));
            const auto name = "Q17 " + juce::String (k);
            CHECK (maker.savePreset (name, true) == SynthProcessor::SaveOutcome::saved);
            files.add (folder.getChildFile (name + presets::extension));
        }
    }

    long watched = 0, bypassedBlocks = 0, switchingBlocks = 0, switches = 0;
    long loads = 0, inits = 0, undos = 0, routeEdits = 0, waveEdits = 0, captures = 0;
    heapCalls = 0;
    lockCalls = 0;
    PatchMaker make (17);
    for (double rate : { 44100.0, 96000.0, 192000.0 })
        for (bool offline : { false, true })
        {
            auto p = std::make_unique<SynthProcessor>();
            p->setPresetFolder (folder);
            p->setOfflineFourTimes (offline);
            p->setNonRealtime (offline);
            p->setRateAndBufferSizeDetails (rate, 512);
            p->prepareToPlay (rate, 512);
            std::atomic<bool> done { false };
            std::atomic<long> turn { 0 };
            std::thread editor ([&]
            {
                PatchMaker other (171);
                const auto anyRoute = [&other]
                {
                    return RouteIdentity { static_cast<ModSource> (1 + other.pick (numModSources - 1)),
                                           static_cast<ModDest> (1 + other.pick (numModDests - 1)),
                                           static_cast<ModSource> (other.pick (numModSources)) };
                };
                while (! done.load())
                {
                    const int what = other.pick (13);
                    const int layer = other.pick (numLayers);
                    p->releaseRetiredWaves();
                    DisplaySnapshot picture;
                    p->readDisplay (picture);
                    p->setDisplayState (other.chance (80), layer);
                    const int slot = other.pick (numRoutes);
                    if (what == 0)      { loads += p->loadPresetFile (files[other.pick (files.size())]) ? 1 : 0; }
                    else if (what == 1) { p->initPatch(); ++inits; }
                    else if (what == 2) { undos += p->undo() ? 1 : 0; }
                    else if (what == 3) { undos += p->redo() ? 1 : 0; }
                    else if (what <= 5) { routeEdits += p->addRoute (slot, anyRoute(), layer) ? 1 : 0; }
                    else if (what == 6) { routeEdits += p->changeRoute (slot, anyRoute(), layer) ? 1 : 0; }
                    else if (what == 7) { routeEdits += p->removeRoute (slot, layer) ? 1 : 0; }
                    else if (what == 10 || what == 11)
                    {
                        auto wave = std::make_shared<WaveData>();
                        wave->samples.assign (static_cast<std::size_t> ((1 + other.pick (3)) * waveFrameSize),
                                              static_cast<std::int16_t> (other.pick (20000) - 10000));
                        waveEdits += p->setWave (layer, other.pick (numOscillators), std::move (wave), 2, "Wave") ? 1 : 0;
                    }
                    else if (what == 12) { captures += p->captureSnapshot (other.pick (numSnapshots)) ? 1 : 0; }
                    else p->editParameter (what == 8 ? SynthProcessor::routeDepthParameter (slot) : other.pick (params::count),
                                           other.between (0.0f, 1.0f));
                    // Several audio blocks between actions, so that most switches finish.
                    const long seen = turn.load();
                    const long wait = other.pick (6);
                    while (! done.load() && turn.load() < seen + 1 + wait)
                        std::this_thread::yield();
                }
            });
            juce::AudioBuffer<float> audio (2, 4096);
            bool wasSwitching = false;
            for (int block = 0; block < 1500; ++block)
            {
                juce::MidiBuffer midi;
                midi.ensureSize (4096);
                const int n = block % 50 == 0 ? 4096 : make.pick (300);
                for (int e = make.pick (10); e > 0; --e)
                {
                    std::uint8_t d[3];
                    make.midi (d);
                    midi.addEvent (d, (d[0] & 0xF0) == 0xD0 ? 2 : 3, n > 0 ? make.pick (n) : 0);
                }
                if (block % 4 == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 36 + make.pick (36), (juce::uint8) 100), 0);
                clockMessages (make, midi, n);
                juce::AudioBuffer<float> view (audio.getArrayOfWritePointers(), 2, n);
                const bool bypass = block % 90 >= 85;
                watching = true;
                if (bypass) p->processBlockBypassed (view, midi);
                else p->processBlock (view, midi);
                watching = false;
                ++watched;
                bypassedBlocks += bypass ? 1 : 0;
                const bool now = p->engineForTests().isSwitching();
                switchingBlocks += now ? 1 : 0;
                switches += now && ! wasSwitching ? 1 : 0;
                wasSwitching = now;
                turn.fetch_add (1);
            }
            done = true;
            editor.join();
        }
    std::printf ("  %ld watched blocks (%ld bypassed) with %ld preset loads, %ld Inits, %ld undos and redos and "
                 "%ld route edits, %ld wave changes, %ld snapshot captures; a switch was still in progress after %ld blocks (%ld separate times)\n"
                 "  %ld heap calls, %ld mutex locks\n",
                 watched, bypassedBlocks, loads, inits, undos, routeEdits, waveEdits, captures,
                 switchingBlocks, switches,
                 heapCalls.load(), lockCalls.load());
    CHECK (loads > 0 && inits > 0 && undos > 0 && routeEdits > 0 && waveEdits > 0 && captures > 0);
    CHECK (switches > 0);
    CHECK (heapCalls == 0);
    CHECK (lockCalls == 0);
    folder.deleteRecursively();
}

// C08: 1,000 mapped controller messages in every block, with learn, wheels and mapping
// changes from another thread. The same counters. The cost is measured and reported;
// it has no limit.
TEST_CASE (c08_no_heap_calls_or_locks_under_dense_controllers)
{
    auto p = std::make_unique<SynthProcessor>();
    p->setRateAndBufferSizeDetails (48000.0, 512);
    p->prepareToPlay (48000.0, 512);
    const auto fill = [] (SynthProcessor& target)
    {
        for (int i = 0; i < synth::controllers::maximumMappings; ++i)
            target.addMapping ({ 1 + i / 16, 40 + i % 16, (i * 11) % params::count });
    };
    fill (*p);
    CHECK (p->controllerMappings().count == 64);

    std::atomic<bool> done { false };
    std::atomic<long> turn { 0 };
    long learns = 0, changes = 0;
    std::thread screen ([&]
    {
        PatchMaker other (808);
        while (! done.load())
        {
            const int what = other.pick (6);
            if (what == 0)      { p->startLearn (other.pick (params::count)); ++learns; }
            else if (what == 1) p->cancelLearn();
            else if (what == 2) { p->removeMapping ((other.pick (64) * 11) % params::count); ++changes; }
            else if (what == 3) { fill (*p); ++changes; }
            else if (what == 4) p->setPitchWheel (other.between (-1.0f, 1.0f));
            else                p->setModWheel (other.between (0.0f, 1.0f));
            p->deliverControllerChanges();
            const long seen = turn.load();
            while (! done.load() && turn.load() == seen)
                std::this_thread::yield();
        }
    });

    PatchMaker make (88);
    juce::AudioBuffer<float> audio (2, 512);
    long watched = 0, messages = 0, notFinite = 0;
    heapCalls = 0;
    lockCalls = 0;
    for (int block = 0; block < 1500; ++block)
    {
        juce::MidiBuffer midi;
        midi.ensureSize (16384);
        if (block % 40 == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 36 + make.pick (36), (juce::uint8) 100), 0);
        for (int e = 0; e < 1000; ++e, ++messages)
            midi.addEvent (juce::MidiMessage::controllerEvent (1 + make.pick (4), 40 + make.pick (16), make.pick (128)),
                           e / 2);
        watching = true;
        if (block % 90 >= 85) p->processBlockBypassed (audio, midi);
        else p->processBlock (audio, midi);
        watching = false;
        ++watched;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                notFinite += std::isfinite (audio.getSample (c, i)) ? 0 : 1;
        turn.fetch_add (1);
    }
    done = true;
    screen.join();
    std::printf ("  %ld watched blocks, %ld controller messages, %ld learns and %ld mapping changes from another "
                 "thread: %ld heap calls, %ld mutex locks, %ld non-finite samples\n",
                 watched, messages, learns, changes, heapCalls.load(), lockCalls.load(), notFinite);
    CHECK (heapCalls == 0);
    CHECK (lockCalls == 0);
    CHECK (notFinite == 0);
}

TEST_CASE (c08_report_the_cost_of_dense_controllers)
{
    // 512 samples at 48 kHz (10.67 ms), eight held keys, 2x. The 64 mappings move 64
    // controls of all three layers.
    for (int pass = 0; pass < 3; ++pass)
    {
        auto p = std::make_unique<SynthProcessor>();
        p->setRateAndBufferSizeDetails (48000.0, 512);
        p->prepareToPlay (48000.0, 512);
        std::vector<int> targets;
        for (const char* name : { "ladder_cutoff", "ladder_res", "svf_cutoff", "svf_res", "env1_attack", "env1_release",
                                  "env2_decay", "lfo1_rate", "lfo2_rate", "osc1_level", "osc2_level", "osc3_level",
                                  "noise_level", "mix_drive", "pan", "level" })
            for (int l = 1; l <= 3 && targets.size() < 48; ++l)
                targets.push_back (indexOf ("l" + std::to_string (l) + "_" + name));
        for (int i = 0; targets.size() < 64; ++i)
            targets.push_back (indexOf ("global_seq_step" + std::string (i < 9 ? "0" : "") + std::to_string (i + 1)
                                        + "_transpose"));
        for (int i = 0; i < 64; ++i)
            p->addMapping ({ 1 + i / 16, 40 + i % 16, targets[static_cast<std::size_t> (i)] });
        CHECK (p->controllerMappings().count == 64);

        juce::AudioBuffer<float> audio (2, 512);
        PatchMaker make (89);
        std::vector<double> milliseconds;
        const int perBlock = pass == 0 ? 0 : pass == 1 ? 16 : 1000;
        for (int block = 0; block < 1500; ++block)
        {
            juce::MidiBuffer midi;
            midi.ensureSize (16384);
            if (block == 0)
                for (int key = 0; key < 8; ++key)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 48 + key * 3, (juce::uint8) 100), 0);
            for (int e = 0; e < perBlock; ++e)
                midi.addEvent (juce::MidiMessage::controllerEvent (1 + make.pick (4), 40 + make.pick (16),
                                                                   40 + make.pick (60)),
                               e * 512 / perBlock);
            const auto start = std::chrono::steady_clock::now();
            p->processBlock (audio, midi);
            const auto stop = std::chrono::steady_clock::now();
            if (block >= 100)
                milliseconds.push_back (std::chrono::duration<double, std::milli> (stop - start).count());
        }
        std::sort (milliseconds.begin(), milliseconds.end());
        std::printf ("  %4d mapped messages per block: median %.3f ms, p99 %.3f ms, worst %.3f ms (block lasts 10.667 ms)\n",
                     perBlock, milliseconds[milliseconds.size() / 2], milliseconds[milliseconds.size() * 99 / 100],
                     milliseconds.back());
    }
}

// Report, with one limit of our own: our parameter adds no heap calls. The locks are
// inside JUCE (AudioProcessorParameter's listener lock and APVTS's listener lists).
TEST_CASE (report_what_juce_does_when_it_delivers_automation_on_the_audio_thread)
{
    auto p = std::make_unique<SynthProcessor>();
    p->prepareToPlay (48000.0, 512);
    PatchMaker make (140);
    for (int i = 0; i < params::count; ++i)                       // warm up: first use may allocate
        p->parameter (i).setValueNotifyingHost (make.between (0.0f, 1.0f));

    heapCalls = 0;
    lockCalls = 0;
    watching = true;
    for (int i = 0; i < params::count; ++i)
        p->parameter (i).setValue (0.123f);
    watching = false;
    const long ownHeap = heapCalls, ownLocks = lockCalls;

    long delivered = 0;
    heapCalls = 0;
    lockCalls = 0;
    for (int round = 0; round < 100; ++round)
        for (int i = 0; i < params::count; ++i, ++delivered)
        {
            const float to = make.between (0.0f, 1.0f);
            watching = true;
            p->parameter (i).setValueNotifyingHost (to);
            watching = false;
        }
    std::printf ("  our setValue alone: %ld heap calls, %ld locks\n", ownHeap, ownLocks);
    std::printf ("  %ld values delivered the way JUCE's VST3 wrapper does it: %ld heap calls, %ld lock calls "
                 "(%.2f per value)\n", delivered, heapCalls.load(), lockCalls.load(),
                 static_cast<double> (lockCalls.load()) / static_cast<double> (delivered));
    CHECK (ownHeap == 0);
    CHECK (ownLocks == 0);
    CHECK (heapCalls == 0);
}

int main()
{
    const juce::ScopedJuceInitialiser_GUI init;
    return testing_::runAll();
}
