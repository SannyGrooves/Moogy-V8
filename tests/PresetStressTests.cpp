// Q10 of docs/PHASE_3_PLAN.md: presets and Init loaded 2,000 times while audio runs. Run it
// under ThreadSanitizer too. The "audio thread" here is an ordinary thread calling
// processBlock as fast as it can; this is not a plug-in host.
#include "PluginRig.h"
#include "TestHarness.h"

#include <atomic>
#include <cmath>
#include <set>
#include <thread>
#include <tuple>

using namespace testutil;
using namespace synth;

namespace
{
    constexpr int numPresets = 8;                    // sounds 1 to 8; sound 0 is Init

    // Everything a preset sets here, as the engine has it. All of it differs between sounds.
    auto markers (const Patch& patch)
    {
        const auto& l = patch.layer[0];
        const auto route = [&l] (int slot)
        {
            const auto& r = l.routes[static_cast<std::size_t> (slot)];
            return std::make_tuple (r.source, r.dest, r.via, r.depth);
        };
        return std::make_tuple (l.svf.cutoffHz, l.ladder.cutoffHz, l.osc[0].level, l.osc[1].level, l.osc[2].level,
                                l.noiseLevel, l.drive, l.lfo[0].rateHz, l.env[0].release, route (0), route (63));
    }

    juce::String writePreset (SynthProcessor& maker, int k)
    {
        maker.initPatch();
        const auto set = [&maker] (const char* id, float plain)
        {
            auto& p = maker.parameter (indexOf (id));
            p.setValueNotifyingHost (params::toNormalised (p.details(), plain));
        };
        const float f = static_cast<float> (k);
        set ("l1_svf_cutoff", 400.0f * f);
        set ("l1_ladder_cutoff", 500.0f * f);
        set ("l1_osc1_level", 90.0f - 5.0f * f);
        set ("l1_osc2_level", 5.0f * f);
        set ("l1_osc3_level", 4.0f * f);
        set ("l1_noise_level", 2.0f * f);
        set ("l1_mix_drive", 3.0f * f);
        set ("l1_lfo1_rate", 0.5f * f);
        set ("l1_env1_release", 0.01f * f);
        CHECK (maker.addRoute (0, { ModSource::lfo1, static_cast<ModDest> (k), ModSource::none }));
        CHECK (maker.addRoute (63, { ModSource::velocity, static_cast<ModDest> (k + 12), ModSource::none }));
        set ("l1_route01_depth", 4.0f * f);
        set ("l1_route64_depth", -3.0f * f);
        const auto name = "Marker " + juce::String (k);
        CHECK (maker.savePreset (name, false) == SynthProcessor::SaveOutcome::saved);
        return name;
    }
}

TEST_CASE (q10_loading_presets_while_playing_never_mixes_two_sounds)
{
    const auto folder = juce::File::createTempFile ("q10");
    std::vector<juce::String> names;
    std::vector<decltype (markers (Patch()))> expected;
    {
        SynthProcessor maker;
        maker.setPresetFolder (folder);
        for (int k = 1; k <= numPresets; ++k)
            names.push_back (writePreset (maker, k));
        // What each sound looks like in the engine, taken from an instance that is not playing.
        Host reference (48000.0);
        reference.plugin->setPresetFolder (folder);
        reference.process (32);
        expected.push_back (markers (reference.plugin->engineForTests().patch()));
        for (int k = 1; k <= numPresets; ++k)
        {
            CHECK (reference.plugin->loadPreset (names[static_cast<std::size_t> (k - 1)]));
            reference.process (2048);                        // long enough for the switch
            expected.push_back (markers (reference.plugin->engineForTests().patch()));
        }
    }
    for (std::size_t a = 0; a < expected.size(); ++a)
        for (std::size_t b = a + 1; b < expected.size(); ++b)
            CHECK (expected[a] != expected[b]);

    SynthProcessor p;
    p.setPresetFolder (folder);
    p.setRateAndBufferSizeDetails (48000.0, 32);
    p.prepareToPlay (48000.0, 32);

    constexpr int loads = 2000;
    std::atomic<bool> done { false };
    std::atomic<long> audioBlocks { 0 };
    int inits = 0, failedLoads = 0, finalSound = -1;
    std::thread loader ([&]
    {
        PatchMaker pause (3010);
        for (int i = 1; i <= loads; ++i)
        {
            const long seen = audioBlocks.load();
            while (audioBlocks.load() == seen)
                std::this_thread::yield();
            // Often long enough for the switch to finish, sometimes not.
            const long wait = pause.pick (12);
            while (audioBlocks.load() < seen + 1 + wait)
                std::this_thread::yield();
            const int k = i == loads ? 5 : pause.pick (numPresets + 1);
            if (k == 0)
            {
                p.initPatch();
                ++inits;
            }
            else if (! p.loadPreset (names[static_cast<std::size_t> (k - 1)]))
                ++failedLoads;
            finalSound = k;
        }
        done = true;
    });

    long mixed = 0, changes = 0, bad = 0, audible = 0;
    int last = 0;
    std::set<int> seenSounds;
    juce::AudioBuffer<float> audio (2, 32);
    juce::MidiBuffer midi;
    PatchMaker notes (3011);
    const auto block = [&]
    {
        // A new note now and then, because a switch ends the notes that were sounding.
        if (notes.chance (8))
            midi.addEvent (juce::MidiMessage::noteOn (1, 40 + notes.pick (24), (juce::uint8) 100), notes.pick (32));
        p.processBlock (audio, midi);
        const auto now = markers (p.engineForTests().patch());
        int which = -1;
        for (std::size_t k = 0; k < expected.size(); ++k)
            if (now == expected[k])
                which = static_cast<int> (k);
        if (which < 0) ++mixed;
        else
        {
            changes += which != last ? 1 : 0;
            last = which;
            seenSounds.insert (which);
        }
        bool loud = false;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 32; ++i)
            {
                bad += std::isfinite (audio.getSample (c, i)) ? 0 : 1;
                loud = loud || std::abs (audio.getSample (c, i)) > 0.001f;
            }
        audible += loud ? 1 : 0;
        audioBlocks.fetch_add (1);
    };
    while (! done.load())
        block();
    loader.join();
    for (int i = 0; i < 64; ++i)
        block();
    std::printf ("  %d loads (%d of them Init) during %ld blocks of 32: the engine changed sound %ld times, "
                 "%zu different sounds, %ld audible blocks\n"
                 "  %ld mixed blocks, %ld non-finite samples, %d failed loads\n",
                 loads, inits, audioBlocks.load(), changes, seenSounds.size(), audible, mixed, bad, failedLoads);
    CHECK (mixed == 0);
    CHECK (bad == 0);
    CHECK (failedLoads == 0);
    CHECK (changes > loads / 10);
    CHECK (static_cast<int> (seenSounds.size()) == numPresets + 1);
    CHECK (audible > 0);
    CHECK (last == finalSound);
    folder.deleteRecursively();
}

int main()  { return testing_::runAll(); }
