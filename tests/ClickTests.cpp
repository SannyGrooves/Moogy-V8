// Phase 1: the approved click-free measure.
// Triangle A2 region, filters off. Within 10 ms either side of an event, the largest
// sample step is at most 1.5 x the summed steady-state largest steps of the voices involved.
#include "TestHarness.h"
#include "TestUtil.h"

#include <functional>

using namespace testutil;
using namespace synth;

namespace
{
    constexpr int a2 = 45;

    double steadyStep (double rate, int note, int velocity, float sensitivity)
    {
        auto p = cleanPatch();
        p.layer[0].velocitySensitivity = sensitivity;
        Rig rig (p, rate);
        rig.on (note, velocity);
        rig.seconds (0.05);
        const auto from = rig.seconds (0.5);
        return maxStep (rig.left, from, rig.left.size());
    }

    struct Event { const char* name; std::function<void (Rig&, Patch&)> run; bool addsVoice; };

    std::vector<Event> events()
    {
        return {
            { "steal",       [] (Rig& r, Patch&)   { r.on (a2 + 8, 127); }, true },
            { "mode change", [] (Rig& r, Patch& p) { p.layer[0].mode = VoiceMode::mono; r.set (p); }, false },
            { "pool change", [] (Rig& r, Patch& p) { p.voicePool = p.voicePool == 8 ? 16 : 8; r.set (p); }, false },
            { "CC 120",      [] (Rig& r, Patch&)   { r.cc (120, 0); }, false },
            { "CC 123",      [] (Rig& r, Patch&)   { r.cc (123, 0); }, false },
        };
    }

    // Largest step / allowed sum, over many event positions within the waveform.
    // fillers: voices besides the first. quietFillers makes them almost silent, which
    // tightens the limit around the voice that is stolen and the new one.
    double worstRatio (const Event& event, double rate, int heldVoices, bool quietFillers)
    {
        const float sensitivity = quietFillers ? 1.0f : 0.0f;
        double allowed = 0.0;
        for (int v = 0; v < heldVoices; ++v)
            allowed += steadyStep (rate, a2 + v, quietFillers && v > 0 ? 1 : 127, sensitivity);
        if (event.addsVoice)
            allowed += steadyStep (rate, a2 + 8, 127, sensitivity);

        double worst = 0.0;
        for (int shot = 0; shot < 40; ++shot)      // spread over one whole cycle of A2
        {
            auto p = cleanPatch();
            p.voicePool = 8;
            p.layer[0].velocitySensitivity = sensitivity;
            Rig rig (p, rate);
            for (int v = 0; v < heldVoices; ++v)
                rig.on (a2 + v, quietFillers && v > 0 ? 1 : 127);
            rig.seconds (0.1);
            rig.render (static_cast<int> (shot * rate / (110.0 * 40.0)));
            const auto at = rig.left.size();
            event.run (rig, p);
            rig.seconds (0.02);
            const auto window = static_cast<std::size_t> (0.01 * rate);
            worst = std::max (worst, maxStep (rig.left, at - window, at + window) / allowed);
        }
        return worst;
    }
}

TEST_CASE (the_measure_detects_a_hard_cut)
{
    double worst = 0.0;
    const double allowed = steadyStep (48000.0, a2, 127, 0.0f);
    for (int shot = 0; shot < 8; ++shot)
    {
        Rig rig (cleanPatch());
        rig.on (a2, 127);
        rig.seconds (0.1);
        rig.render (shot * 55);
        const auto at = rig.left.size();
        rig.engine->reset();               // deliberately cuts the sound with no fade
        rig.seconds (0.02);
        worst = std::max (worst, maxStep (rig.left, at - 480, at + 480) / allowed);
    }
    std::printf ("  hard cut: %.1f x (must be far above 1.5)\n", worst);
    CHECK (worst > 10.0);
}

TEST_CASE (approved_measure_with_eight_voices)
{
    for (const auto& event : events())
    {
        double worst = 0.0;
        for (double rate : hostRates)
            worst = std::max (worst, worstRatio (event, rate, 8, false));
        std::printf ("  %-12s %.3f x the summed steady step (limit 1.5)\n", event.name, worst);
        CHECK (worst <= 1.5);
    }
}

// The approved measure with only one voice sounding, so no other voice can hide a click.
TEST_CASE (approved_measure_with_one_voice)
{
    for (const auto& event : events())
    {
        if (event.addsVoice)
            continue;
        double worst = 0.0;
        for (double rate : hostRates)
            worst = std::max (worst, worstRatio (event, rate, 1, false));
        std::printf ("  %-12s %.3f x (one voice)\n", event.name, worst);
        CHECK (worst <= 1.5);
    }
}

TEST_CASE (stricter_steal_with_quiet_fillers)
{
    double worst = 0.0;
    for (double rate : hostRates)
        worst = std::max (worst, worstRatio (events()[0], rate, 8, true));
    std::printf ("  steal with 7 near-silent voices: %.3f x\n", worst);
    CHECK (worst <= 1.5);
}

int main() { return testing_::runAll(); }
