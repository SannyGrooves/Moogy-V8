#pragma once
// What a session holds besides parameter values: routes and session settings (D119).
// Plain data, so a whole copy can be handed to the audio thread without locks.
#include "synth/Controllers.h"
#include "synth/Parameters.h"

#include <array>
#include <cstring>
#include <memory>
#include <type_traits>

namespace synth
{
// Fixed names written into saved sessions. Order matches ModSource and ModDest.
// HOW TO CHANGE: add new entries at the end. Never rename one.
constexpr const char* modSourceNames[] = {
    "none", "env1", "env2", "env3", "lfo1", "lfo2", "lfo3", "lfo4",
    "velocity", "key", "modwheel", "pitchbend", "channelpressure", "polypressure", "xyx", "xyy" };
constexpr const char* modDestNames[] = {
    "none", "osc1pitch", "osc2pitch", "osc3pitch", "osc1shape", "osc2shape", "osc3shape",
    "osc1width", "osc2width", "osc3width", "osc1level", "osc2level", "osc3level",
    "noiselevel", "mixerdrive", "svfcutoff", "laddercutoff", "svfresonance", "ladderresonance",
    "amplevel", "pan", "lfo1rate", "lfo2rate", "lfo3rate", "lfo4rate",
    "osc1position", "osc2position", "osc3position", "osc1fm", "osc2fm", "osc3fm" };
static_assert (sizeof (modSourceNames) / sizeof (modSourceNames[0]) == numModSources, "name every source");
static_assert (sizeof (modDestNames) / sizeof (modDestNames[0]) == numModDests, "name every destination");

template <std::size_t N>
inline int nameIndex (const char* const (&names)[N], const char* name) noexcept
{
    for (std::size_t i = 0; i < N; ++i)
        if (std::strcmp (names[i], name) == 0)
            return static_cast<int> (i);
    return -1;
}

struct RouteIdentity
{
    ModSource source = ModSource::none;
    ModDest   dest = ModDest::none;
    ModSource via = ModSource::none;

    bool isUsed() const noexcept { return source != ModSource::none && dest != ModDest::none; }
    bool operator== (const RouteIdentity& o) const noexcept { return source == o.source && dest == o.dest && via == o.via; }
};

using RouteTable = std::array<std::array<RouteIdentity, numRoutes>, numLayers>;

// F11: one wave for each oscillator of each layer.
constexpr int numWaveSlots = numLayers * numOscillators;
inline constexpr int waveSlot (int layer, int oscillator) noexcept { return layer * numOscillators + oscillator; }
using SnapshotSet = std::array<Snapshot, numSnapshots>;

// What a sound holds besides parameters and routes: the drawn or imported waves and the
// snapshots. An empty wave slot is the plain sine. A WaveData is never changed once it
// is here, so copies share it.
struct SoundData
{
    std::array<std::shared_ptr<const WaveData>, numWaveSlots> waves {};
    SnapshotSet snapshots {};

    static bool sameWave (const std::shared_ptr<const WaveData>& a, const std::shared_ptr<const WaveData>& b) noexcept
    {
        return a == b || (a != nullptr && b != nullptr && *a == *b);
    }
    static bool sameSnapshot (const Snapshot& a, const Snapshot& b) noexcept
    {
        return a.captured == b.captured && (! a.captured || a.value == b.value);
    }
    bool operator== (const SoundData& o) const noexcept
    {
        for (std::size_t i = 0; i < waves.size(); ++i)
            if (! sameWave (waves[i], o.waves[i]))
                return false;
        for (std::size_t i = 0; i < snapshots.size(); ++i)
            if (! sameSnapshot (snapshots[i], o.snapshots[i]))
                return false;
        return true;
    }
    bool operator!= (const SoundData& o) const noexcept { return ! (*this == o); }
};

// The part of a session the audio thread needs.
struct AudioSession
{
    RouteTable routes {};
    std::array<const WaveTable*, numWaveSlots> tables {};   // built; owned by whoever publishes
    SnapshotSet snapshots {};
    controllers::Table controls {};    // F22: used by the plug-in, not by the engine
    int voicePool = 16;
    unsigned soundNumber = 0;     // goes up with every preset load or Init: the engine switches
    unsigned loadNumber = 0;      // goes up with every project load
    unsigned revision = 0;          // changes whenever the content changes
};
static_assert (std::is_trivially_copyable<AudioSession>::value, "must stay plain data");

using ParameterValues = std::array<float, params::count>;

inline ParameterValues defaultValues()
{
    ParameterValues v {};
    for (std::size_t i = 0; i < v.size(); ++i)
        v[i] = params::table()[i].defaultValue;
    return v;
}

// Turns parameter values and a session into an engine patch. No allocation: `info` is
// params::table().
inline void buildPatch (Patch& patch, const std::vector<params::Info>& info,
                        const ParameterValues& values, const AudioSession& session) noexcept
{
    patch = Patch();
    patch.voicePool = session.voicePool;
    for (std::size_t l = 0; l < numLayers; ++l)
        for (std::size_t r = 0; r < numRoutes; ++r)
        {
            auto& route = patch.layer[l].routes[r];
            route.source = session.routes[l][r].source;
            route.dest = session.routes[l][r].dest;
            route.via = session.routes[l][r].via;
        }
    for (std::size_t l = 0; l < numLayers; ++l)
        for (std::size_t o = 0; o < numOscillators; ++o)
            patch.layer[l].osc[o].table = session.tables[l * numOscillators + o];
    patch.snapshots = session.snapshots;
    for (std::size_t i = 0; i < values.size(); ++i)
        params::apply (patch, info[i], values[i]);
}
} // namespace synth
