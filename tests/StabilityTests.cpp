// T03: numerical stability across sample rates, block sizes and 10,000 random patches.
#include "RandomPatch.h"
#include "TestHarness.h"

using namespace testutil;
using namespace synth;

TEST_CASE (t03_ten_thousand_random_patches)
{
    const int blocks[] = { 0, 1, 16, 64, 128, 511, 512, 4096, 9000 };
    constexpr int totalPatches = 10008;                  // 6 rates x 2 factors x 834
    constexpr int perRun = totalPatches / 12;

    PatchMaker make (3);
    long samples = 0;
    int patches = 0, badSamples = 0, overCeiling = 0;
    std::uint64_t voiceFaults = 0, outputFaults = 0, overflows = 0;
    int maxActive = 0;
    std::vector<float> left (9000), right (9000);

    for (double rate : hostRates)
        for (int factor : { 2, 4 })
        {
            Rig rig (rate, factor);
            for (int i = 0; i < perRun; ++i, ++patches)
            {
                Patch p = make.make();
                rig.set (p);
                p.sanitise();
                const double ceiling = 1.0;                      // 0 dBFS, reported only
                rig.engine->setTempo (make.chance (2) ? std::nan ("") : make.between (1.0f, 500.0f));
                const int events = 1 + make.pick (8);
                for (int e = 0; e <= events; ++e)
                {
                    std::uint8_t d[3];
                    make.midi (d);
                    rig.engine->handleMidi (d, (d[0] & 0xF0) == 0xD0 ? 2 : 3);
                    // Mostly short blocks, with every listed size used regularly.
                    int size = blocks[make.pick (5)];
                    if (e == events)
                        size = i % 40 == 0 ? blocks[7 + (i / 40) % 2] : blocks[(i % 7)];
                    left[0] = right[0] = 0.0f;
                    rig.engine->render (left.data(), right.data(), size);
                    for (int s = 0; s < size; ++s)
                        for (float x : { left[static_cast<std::size_t> (s)], right[static_cast<std::size_t> (s)] })
                        {
                            badSamples += std::isfinite (x) ? 0 : 1;
                            overCeiling += std::abs (static_cast<double> (x)) > ceiling ? 1 : 0;
                        }
                    samples += size;
                    maxActive = std::max (maxActive, rig.engine->activeVoiceCount());
                }
                if (i % 25 == 24)
                {
                    voiceFaults += rig.engine->statistics().voiceFaults;
                    outputFaults += rig.engine->statistics().outputFaults;
                    overflows += rig.engine->statistics().fadeOverflows;
                    rig.engine->reset();
                }
            }
            voiceFaults += rig.engine->statistics().voiceFaults;
            outputFaults += rig.engine->statistics().outputFaults;
            overflows += rig.engine->statistics().fadeOverflows;
        }

    std::printf ("  %d patches, %ld output samples, up to %d voices\n", patches, samples, maxActive);
    std::printf ("  non-finite %d, over 0 dBFS %d, voice faults %llu, output faults %llu, fade overflows %llu\n",
                 badSamples, overCeiling, static_cast<unsigned long long> (voiceFaults),
                 static_cast<unsigned long long> (outputFaults), static_cast<unsigned long long> (overflows));
    CHECK (patches >= 10000);
    CHECK (badSamples == 0);
    // Reported only: there is no limiter since 1.3, so random patches may pass 0 dBFS.
    CHECK (voiceFaults == 0);          // the fault guard must not be hiding unstable DSP
    CHECK (outputFaults == 0);
}

// T03 again with everything added in Phases 4 to 21 switched on at random.
TEST_CASE (t03_random_patches_with_every_new_feature)
{
    PatchMaker make (33);
    std::vector<float> left (4096), right (4096);
    long samples = 0;
    int patches = 0, badSamples = 0, overCeiling = 0;
    std::uint64_t voiceFaults = 0, outputFaults = 0;
    for (double rate : hostRates)
        for (int factor : { 2, 4 })
        {
            Rig rig (rate, factor);
            for (int i = 0; i < 150; ++i, ++patches)
            {
                Patch p = make.make();
                make.addNewFeatures (p);
                rig.set (p);
                const double ceiling = 1.0;                      // 0 dBFS, reported only
                rig.engine->setHostTransport (make.chance (80), make.between (20.0f, 300.0f), make.chance (50),
                                              make.chance (90), make.between (0.0f, 64.0f));
                const int events = 3 + make.pick (10);
                for (int e = 0; e <= events; ++e)
                {
                    std::uint8_t d[3];
                    make.midi (d);
                    if (make.chance (10))
                    {
                        const std::uint8_t realtime = static_cast<std::uint8_t> (make.chance (80) ? 0xF8 : 0xFA + make.pick (3));
                        rig.engine->handleMidi (&realtime, 1);
                    }
                    rig.engine->handleMidi (d, (d[0] & 0xF0) == 0xD0 ? 2 : 3);
                    const int size = e == events && i % 5 == 0 ? 4096 : 1 + make.pick (600);
                    rig.engine->render (left.data(), right.data(), size);
                    DisplaySnapshot shown;
                    rig.engine->describe (make.pick (3), shown);
                    for (int s = 0; s < size; ++s)
                        for (float x : { left[static_cast<std::size_t> (s)], right[static_cast<std::size_t> (s)] })
                        {
                            badSamples += std::isfinite (x) ? 0 : 1;
                            overCeiling += std::abs (static_cast<double> (x)) > ceiling ? 1 : 0;
                        }
                    samples += size;
                }
                if (i % 25 == 24)
                {
                    voiceFaults += rig.engine->statistics().voiceFaults;
                    outputFaults += rig.engine->statistics().outputFaults;
                    rig.engine->reset();
                }
            }
            voiceFaults += rig.engine->statistics().voiceFaults;
            outputFaults += rig.engine->statistics().outputFaults;
        }
    std::printf ("  %d patches, %ld output samples; non-finite %d, over 0 dBFS %d, voice faults %llu, output faults %llu\n",
                 patches, samples, badSamples, overCeiling, static_cast<unsigned long long> (voiceFaults),
                 static_cast<unsigned long long> (outputFaults));
    CHECK (badSamples == 0);
    // Reported only: there is no limiter since 1.3, so random patches may pass 0 dBFS.
    CHECK (voiceFaults == 0);
    CHECK (outputFaults == 0);
}

int main() { return testing_::runAll(); }
