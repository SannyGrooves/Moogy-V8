// Q18 of docs/PHASE_3_PLAN.md, report only: a measurement, not a test, and not a CPU-target
// test (T09 stays Not run). 48 kHz, blocks of 128, 2x, 16 held voices, 3 saws, both
// filters in series. Run it on an idle machine, from a Release build.
#include "PluginRig.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

using namespace testutil;
using namespace synth;

namespace
{
    constexpr double rate = 48000.0;
    constexpr int block = 128;
    constexpr double blockMs = 1000.0 * block / rate;
    using WallClock = std::chrono::steady_clock;

    double since (WallClock::time_point from)  { return std::chrono::duration<double, std::milli> (WallClock::now() - from).count(); }

    struct Times
    {
        std::vector<double> ms;
        double at (double share)
        {
            std::sort (ms.begin(), ms.end());
            return ms[static_cast<std::size_t> (share * static_cast<double> (ms.size() - 1))];
        }
    };

    session::Data sound (int routes)
    {
        session::Data d;
        const auto put = [&d] (const std::string& id, float v) { d.values[static_cast<std::size_t> (indexOf (id))] = v; };
        for (int o = 1; o <= 3; ++o)
            put ("l1_osc" + std::to_string (o) + "_level", 30.0f);
        put ("l1_svf_cutoff", 3000.0f);
        put ("l1_svf_res", 30.0f);
        put ("l1_ladder_cutoff", 2000.0f);
        put ("l1_ladder_res", 40.0f);
        for (int r = 0; r < routes; ++r)
        {
            d.routes[0][static_cast<std::size_t> (r)] = {
                static_cast<ModSource> (1 + r % (numModSources - 1)),
                static_cast<ModDest> (1 + r % (numModDests - 1)), ModSource::none };
            const auto number = std::to_string (r + 1);
            put ("l1_route" + std::string (r < 9 ? "0" : "") + number + "_depth", 5.0f);
        }
        return d;
    }

    void hold (SynthProcessor& p, juce::AudioBuffer<float>& audio)
    {
        juce::MidiBuffer midi;
        for (int n = 0; n < 16; ++n)
            midi.addEvent (juce::MidiMessage::noteOn (1, 40 + 3 * n, (juce::uint8) 100), 0);
        p.processBlock (audio, midi);
    }

    void processing (int routes)
    {
        auto p = std::make_unique<SynthProcessor>();
        load (*p, sound (routes));
        p->setRateAndBufferSizeDetails (rate, block);
        p->prepareToPlay (rate, block);
        juce::AudioBuffer<float> audio (2, block);
        hold (*p, audio);
        Times t;
        juce::MidiBuffer none;
        for (int i = 0; i < 400; ++i)
            p->processBlock (audio, none);
        for (int i = 0; i < 8000; ++i)
        {
            const auto from = WallClock::now();
            p->processBlock (audio, none);
            t.ms.push_back (since (from));
        }
        std::printf ("  %2d routes, %2d voices:  median %.4f ms (%.1f%% of a block), 99th percentile %.4f ms (%.1f%%)\n",
                     routes, p->voicesPlaying(), t.at (0.5), 100.0 * t.at (0.5) / blockMs,
                     t.at (0.99), 100.0 * t.at (0.99) / blockMs);
    }
}

int main()
{
    const juce::ScopedJuceInitialiser_GUI init;
    std::printf ("Processing (a block of %d at %.0f Hz lasts %.4f ms)\n", block, rate, blockMs);
    for (int routes : { 0, 8, 64 })
        processing (routes);

    const auto folder = juce::File::createTempFile ("q18");
    {
        SynthProcessor maker;
        maker.setPresetFolder (folder);
        for (int k = 0; k < 2; ++k)
        {
            load (maker, sound (k == 0 ? 8 : 64));
            if (maker.savePreset ("Cost " + juce::String (k), true) != SynthProcessor::SaveOutcome::saved)
                return 1;
        }
    }

    // The blocks around a switch: loads alternate between two presets with 16 voices held.
    auto p = std::make_unique<SynthProcessor>();
    p->setPresetFolder (folder);
    p->setRateAndBufferSizeDetails (rate, block);
    p->prepareToPlay (rate, block);
    juce::AudioBuffer<float> audio (2, block);
    juce::MidiBuffer none;
    Times first, worstAfter, loads;
    for (int trial = 0; trial < 500; ++trial)
    {
        hold (*p, audio);
        for (int i = 0; i < 20; ++i)
            p->processBlock (audio, none);
        const auto loadFrom = WallClock::now();
        if (! p->loadPreset ("Cost " + juce::String (trial % 2)))
            return 1;
        loads.ms.push_back (since (loadFrom));
        double worst = 0.0;
        for (int i = 0; i < 3; ++i)                       // the 3 ms fade ends in the second block
        {
            const auto from = WallClock::now();
            p->processBlock (audio, none);
            const double took = since (from);
            if (i == 0) first.ms.push_back (took);
            else worst = std::max (worst, took);
        }
        worstAfter.ms.push_back (worst);
    }
    std::printf ("Sound switch, 500 times, 16 voices (the first block also builds the new patch)\n"
                 "  first block after a load:  median %.4f ms, 99th percentile %.4f ms, largest %.4f ms\n"
                 "  slower of the next two:    median %.4f ms, 99th percentile %.4f ms, largest %.4f ms\n",
                 first.at (0.5), first.at (0.99), first.at (1.0), worstAfter.at (0.5), worstAfter.at (0.99), worstAfter.at (1.0));
    std::printf ("One preset load while playing (screen's thread, 500 times, file probably cached):\n"
                 "  median %.3f ms, 99th percentile %.3f ms, largest %.3f ms\n", loads.at (0.5), loads.at (0.99), loads.at (1.0));

    for (int i = 0; i < 2000; ++i)
        if (! folder.getChildFile ("Listed " + juce::String (i) + presets::extension).replaceWithText ("x"))
            return 1;
    Times listing;
    int listed = 0;
    for (int i = 0; i < 50; ++i)
    {
        const auto from = WallClock::now();
        const auto found = presets::list (folder);
        listing.ms.push_back (since (from));
        listed = found.names.size();
    }
    std::printf ("Listing a folder of 2002 files (%d listed), 50 times, directory probably cached:\n"
                 "  median %.2f ms, largest %.2f ms\n", listed, listing.at (0.5), listing.at (1.0));
    folder.deleteRecursively();
    return 0;
}
