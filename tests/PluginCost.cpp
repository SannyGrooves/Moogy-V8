// P18, report only: the cost of the plug-in's processing against the engine alone, at
// 48 kHz and 128 samples, 2x. Not a CPU-target test: T09 stays Not run.
//
// Load: layer 1 of the D027 reference (16 held voices, 3 saws, both filters in series,
// 8 routes). In the "changing" rows every continuous parameter moves a little every block.
// Lists, switches and whole-number parameters are held still, because changing voice mode
// or pool every block would fade the voices out and measure something else.
#include "PluginRig.h"

#include <chrono>
#include <cstdio>
#include <cstring>

using namespace testutil;
using namespace synth;

namespace
{
    constexpr double rate = 48000.0;
    constexpr int block = 128;

    session::Data referenceSession()
    {
        session::Data d;
        const auto put = [&d] (const std::string& id, float v) { d.values[static_cast<std::size_t> (indexOf (id))] = v; };
        for (int o = 1; o <= 3; ++o)
            put ("l1_osc" + std::to_string (o) + "_level", 30.0f);
        put ("l1_osc2_freq", 0.07f);
        put ("l1_osc3_octave", 1.0f);
        put ("l1_svf_cutoff", 3000.0f);
        put ("l1_svf_res", 30.0f);
        put ("l1_ladder_cutoff", 2000.0f);
        put ("l1_ladder_res", 40.0f);
        put ("l1_ladder_env2", 30.0f);
        for (int i = 0; i < 4; ++i)
            put ("l1_lfo" + std::to_string (i + 1) + "_rate", 0.5f + static_cast<float> (i) * 1.7f);
        const RouteIdentity routes[8] = {
            { ModSource::lfo1, ModDest::svfCutoff, ModSource::none },
            { ModSource::lfo2, ModDest::ladderCutoff, ModSource::none },
            { ModSource::lfo3, ModDest::osc2Pitch, ModSource::none },
            { ModSource::lfo4, ModDest::pan, ModSource::none },
            { ModSource::envelope3, ModDest::ladderResonance, ModSource::none },
            { ModSource::velocity, ModDest::ampLevel, ModSource::none },
            { ModSource::modWheel, ModDest::svfResonance, ModSource::none },
            { ModSource::key, ModDest::svfCutoff, ModSource::none } };
        const float depths[8] = { 10.0f, 10.0f, 1.0f, 50.0f, 20.0f, 10.0f, 20.0f, 20.0f };
        for (int r = 0; r < 8; ++r)
        {
            d.routes[0][static_cast<std::size_t> (r)] = routes[r];
            put ("l1_route0" + std::to_string (r + 1) + "_depth", depths[r]);
        }
        return d;
    }

    struct Times
    {
        std::vector<double> ms;
        void add (std::chrono::steady_clock::time_point from)
        {
            ms.push_back (std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - from).count());
        }
        double at (double share)
        {
            std::sort (ms.begin(), ms.end());
            return ms[static_cast<std::size_t> (share * static_cast<double> (ms.size() - 1))];
        }
    };

    enum class Kind { engineAlone, engineChanging, pluginStill, pluginChanging };

    void run (const char* name, Kind kind, double seconds)
    {
        const bool changing = kind == Kind::engineChanging || kind == Kind::pluginChanging;
        const bool plugin = kind == Kind::pluginStill || kind == Kind::pluginChanging;
        const auto data = referenceSession();
        const auto& table = params::table();

        auto p = std::make_unique<SynthProcessor>();
        load (*p, data);
        p->setRateAndBufferSizeDetails (rate, block);
        p->prepareToPlay (rate, block);
        auto engine = std::make_unique<SynthEngine>();
        SynthEngine::Options options;
        options.fixedLatencySamples = 18;
        engine->prepare (rate, options);
        AudioSession routes;
        routes.routes = data.routes;
        Patch patch;
        ParameterValues values = data.values;
        buildPatch (patch, table, values, routes);
        engine->setPatch (patch);

        // Two nearby values for every continuous parameter.
        std::vector<int> moving;
        std::vector<float> here (params::count), there (params::count);
        for (int i = 0; i < params::count; ++i)
        {
            const auto& info = table[static_cast<std::size_t> (i)];
            const float n = params::toNormalised (info, data.values[static_cast<std::size_t> (i)]);
            here[static_cast<std::size_t> (i)] = n;
            there[static_cast<std::size_t> (i)] = n > 0.5f ? n - 0.002f : n + 0.002f;
            if (! info.isStepped())
                moving.push_back (i);
        }

        juce::AudioBuffer<float> audio (2, block);
        juce::MidiBuffer notes, none;
        for (int n = 0; n < 16; ++n)
            notes.addEvent (juce::MidiMessage::noteOn (1, 36 + n * 2, (juce::uint8) 100), 0);
        if (plugin)
            p->processBlock (audio, notes);
        else
            for (int n = 0; n < 16; ++n)
                engine->noteOn (36 + n * 2, 100);

        const int warm = static_cast<int> (3.0 * rate / block), measured = static_cast<int> (seconds * rate / block);
        Times processing, delivery;
        double checksum = 0.0;
        for (int b = 0; b < warm + measured; ++b)
        {
            const auto& target = b % 2 == 0 ? there : here;
            if (changing && plugin)
            {
                const auto start = std::chrono::steady_clock::now();
                for (int i : moving)
                    p->parameter (i).setValueNotifyingHost (target[static_cast<std::size_t> (i)]);
                if (b >= warm) delivery.add (start);
            }
            else if (changing)
                for (int i : moving)
                    values[static_cast<std::size_t> (i)] = params::fromNormalised (table[static_cast<std::size_t> (i)],
                                                                                  target[static_cast<std::size_t> (i)]);
            const auto start = std::chrono::steady_clock::now();
            if (plugin)
                p->processBlock (audio, none);
            else
            {
                const juce::ScopedNoDenormals noDenormals;
                if (changing)
                {
                    buildPatch (patch, table, values, routes);
                    engine->setPatch (patch);
                }
                engine->render (audio.getWritePointer (0), audio.getWritePointer (1), block);
            }
            if (b >= warm) processing.add (start);
            checksum += std::abs (audio.getSample (0, 0));
        }
        const int voices = plugin ? p->engineForTests().activeVoiceCount() : engine->activeVoiceCount();
        std::printf ("| %s | %d | %zu | %.3f | %.3f | %.3f |\n", name, voices, changing ? moving.size() : std::size_t { 0 },
                     processing.at (0.5), processing.at (0.99), delivery.ms.empty() ? 0.0 : delivery.at (0.5));
        std::fflush (stdout);
        if (checksum <= 0.0)
            std::printf ("warning: silent run\n");
    }
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI init;
    const double seconds = argc > 1 && std::strcmp (argv[1], "--quick") == 0 ? 3.0 : 20.0;
    std::printf ("## P18, 48 kHz, 128 samples, 2x (%.0f s per row; block = %.3f ms)\n\n", seconds, 1000.0 * block / rate);
    std::printf ("| Case | Voices | Parameters moving | Median ms | 99th percentile ms | Delivery before the block, median ms |\n"
                 "|---|---|---|---|---|---|\n");
    for (int round = 1; round <= 2; ++round)
    {
        run ("Engine alone, nothing moving", Kind::engineAlone, seconds);
        run ("Plug-in, nothing moving", Kind::pluginStill, seconds);
        run ("Engine alone, patch applied every block", Kind::engineChanging, seconds);
        run ("Plug-in, parameters moving every block", Kind::pluginChanging, seconds);
    }
}
