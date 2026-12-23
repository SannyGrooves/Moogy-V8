#pragma once
// The test phrase of D061: four single notes of half a second, a chord for two seconds,
// then silence. Used by the `release_sounds` and `randomizer` tests.
#include "TestUtil.h"
#include "synth/Factory.h"

#include <memory>

namespace testutil
{
struct Phrase
{
    bool finite = true;
    double phraseDb = -240.0;       // RMS while playing, both channels together
    double peakDb = -240.0;         // the highest sample of the whole render
    double tailDb = -240.0;         // the highest sample in the second that starts `tailSeconds` after release
};

inline Phrase playPhrase (const synth::ParameterValues& values, const synth::RouteTable& routes, bool bass, double tailSeconds)
{
    constexpr double rate = 48000.0;
    synth::AudioSession session;
    session.routes = routes;
    auto patch = std::make_unique<synth::Patch>();
    synth::buildPatch (*patch, synth::params::table(), values, session);

    const int single[] = { bass ? 36 : 60, bass ? 43 : 64, bass ? 36 : 67, bass ? 41 : 72 };
    const int chord[] = { bass ? 36 : 60, bass ? 43 : 64, bass ? 48 : 67 };
    Rig rig (*patch, rate, 2);
    for (int note : single)
    {
        rig.on (note, 100);
        rig.seconds (0.4);
        rig.off (note);
        rig.seconds (0.1);
    }
    for (int note : chord)
        rig.on (note, 100);
    rig.seconds (2.0);
    const auto played = rig.left.size();
    for (int note : chord)
        rig.off (note);
    rig.seconds (tailSeconds + 1.0);

    Phrase result;
    for (const auto* channel : { &rig.left, &rig.right })
        for (float v : *channel)
            result.finite = result.finite && std::isfinite (v);
    result.phraseDb = toDb (std::sqrt (0.5 * (std::pow (rms (rig.left, 0, played), 2.0)
                                              + std::pow (rms (rig.right, 0, played), 2.0))));
    result.peakDb = toDb (std::max (peak (rig.left, 0, rig.left.size()), peak (rig.right, 0, rig.right.size())));
    const auto from = played + static_cast<std::size_t> (tailSeconds * rate);
    result.tailDb = toDb (std::max (peak (rig.left, from, rig.left.size()), peak (rig.right, from, rig.right.size())));
    return result;
}
} // namespace testutil
