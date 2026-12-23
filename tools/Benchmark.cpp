// CPU measurement after D027: per-block time at 48 kHz and 128 samples.
// 5 s of audio as warm-up, then 60 s of audio, rendered as fast as possible (not paced).
// Information only: the CPU machine is not chosen (D106) and the 2 effects do not exist.
#include "TestUtil.h"

#include <chrono>
#include <cstdio>
#include <cstring>

using namespace testutil;
using namespace synth;

namespace
{
    constexpr double rate = 48000.0;
    constexpr int block = 128;
    const double blockMs = 1000.0 * block / rate;

    LayerSettings referenceLayer()
    {
        auto p = cleanPatch (Waveform::saw);
        auto l = p.layer[0];
        for (auto& o : l.osc)
        {
            o.wave = Waveform::saw;
            o.level = 0.3f;
        }
        l.osc[1].semitones = 0.07f;
        l.osc[2].octave = -1;
        l.svf.on = l.ladder.on = true;
        l.svf.cutoffHz = 3000.0f;
        l.svf.resonance = 0.3f;
        l.ladder.cutoffHz = 2000.0f;
        l.ladder.resonance = 0.4f;
        l.ladder.envelopeAmount = 0.3f;
        for (auto& e : l.env)
            e.sustain = 0.7f;
        for (std::size_t i = 0; i < 4; ++i)
            l.lfo[i].rateHz = 0.5f + static_cast<float> (i) * 1.7f;
        const Route routes[8] = {
            { ModSource::lfo1, ModDest::svfCutoff, ModSource::none, 0.1f },
            { ModSource::lfo2, ModDest::ladderCutoff, ModSource::none, 0.1f },
            { ModSource::lfo3, ModDest::osc2Pitch, ModSource::none, 0.01f },
            { ModSource::lfo4, ModDest::pan, ModSource::none, 0.5f },
            { ModSource::envelope3, ModDest::ladderResonance, ModSource::none, 0.2f },
            { ModSource::velocity, ModDest::ampLevel, ModSource::none, 0.1f },
            { ModSource::modWheel, ModDest::svfResonance, ModSource::none, 0.2f },
            { ModSource::key, ModDest::svfCutoff, ModSource::none, 0.2f } };
        for (std::size_t i = 0; i < 8; ++i)
            l.routes[i] = routes[i];
        return l;
    }

    void run (const char* name, const Patch& p, int notes, int factor, double seconds)
    {
        Rig rig (p, rate, factor);
        for (int n = 0; n < notes; ++n)
            rig.on (36 + n * 2, 100);
        std::vector<float> a (block), b (block);
        for (int i = 0; i < static_cast<int> (5.0 * rate / block); ++i)
            rig.engine->render (a.data(), b.data(), block);
        std::vector<double> times;
        times.reserve (static_cast<std::size_t> (seconds * rate / block) + 1);
        double checksum = 0.0;
        for (int i = 0; i < static_cast<int> (seconds * rate / block); ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            rig.engine->render (a.data(), b.data(), block);
            times.push_back (std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count());
            checksum += std::abs (a[0]);
        }
        std::sort (times.begin(), times.end());
        const double median = times[times.size() / 2];
        const double p99 = times[static_cast<std::size_t> (0.99 * static_cast<double> (times.size() - 1))];
        std::printf ("| %s | %d | %.3f | %.3f | %.3f | %.0f%% |\n", name, rig.engine->activeVoiceCount(), median, p99,
                     times.back(), 100.0 * p99 / blockMs);
        std::fflush (stdout);
        if (checksum <= 0.0)
            std::printf ("warning: silent run\n");
    }
}

int main (int argc, char** argv)
{
    const double seconds = argc > 1 && std::strcmp (argv[1], "--quick") == 0 ? 5.0 : 60.0;
    Patch reference;
    reference.layer[0] = referenceLayer();

    Patch heavy;
    heavy.voicePool = 32;
    for (auto& l : heavy.layer)
    {
        l = referenceLayer();
        for (std::size_t r = 0; r < numRoutes; ++r)
        {
            auto& route = l.routes[r];
            route.source = static_cast<ModSource> (1 + r % (numModSources - 3));   // not the 2 pad sources, so figures compare with earlier ones
            route.dest = static_cast<ModDest> (1 + r % (numModDests - 1));
            route.depth = 0.02f;
        }
    }

    std::printf ("## CPU, 48 kHz, 128 samples (%.0f s of audio per row; block = %.3f ms)\n\n", seconds, blockMs);
    std::printf ("| Load | Voices | Median ms | 99th percentile ms | Max ms | 99th percentile, share of one core |\n|---|---|---|---|---|---|\n");
    run ("Reference without delay and reverb, 2x", reference, 16, 2, seconds);
    run ("Same, 4x", reference, 16, 4, seconds);
    run ("Heavy: 3 layers, 64 routes each, 2x", heavy, 11, 2, seconds);
}
