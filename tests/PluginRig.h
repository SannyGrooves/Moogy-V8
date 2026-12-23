#pragma once
// Drives the JUCE processor the way a host does. This is NOT a plug-in host or validator.
#include "PluginProcessor.h"
#include "RandomPatch.h"

#include <cstring>
#include <memory>
#include <vector>

namespace testutil
{
using synth::params::count;

inline int indexOf (const std::string& id)
{
    const int i = synth::params::indexOf (id);
    if (i < 0) { std::printf ("unknown parameter %s\n", id.c_str()); std::abort(); }
    return i;
}

struct Midi { int at; int status, a, b; };      // `at` is a sample position from the start

struct Host
{
    std::unique_ptr<SynthProcessor> plugin = std::make_unique<SynthProcessor>();
    std::vector<float> left, right;             // everything rendered so far
    double rate = 48000.0;

    Host() = default;
    explicit Host (double sampleRate, bool offline = false)  { prepare (sampleRate, offline); }

    void prepare (double sampleRate, bool offline = false)
    {
        rate = sampleRate;
        plugin->setNonRealtime (offline);
        plugin->setRateAndBufferSizeDetails (sampleRate, 512);
        plugin->prepareToPlay (sampleRate, 512);
    }

    SynthParameter& param (const std::string& id)           { return plugin->parameter (indexOf (id)); }
    // As a host does it: by position.
    void position (int index, float n)                      { plugin->parameter (index).setValueNotifyingHost (n); }
    void set (const std::string& id, float plainValue)
    {
        auto& p = param (id);
        p.setValueNotifyingHost (synth::params::toNormalised (p.details(), plainValue));
    }

    std::size_t process (int n, const juce::MidiBuffer& midi = {}, bool bypassed = false)
    {
        juce::AudioBuffer<float> audio (2, n);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
                audio.setSample (c, i, 0.25f);       // hosts may hand over dirty buffers
        juce::MidiBuffer events (midi);
        if (bypassed) plugin->processBlockBypassed (audio, events);
        else plugin->processBlock (audio, events);
        const auto at = left.size();
        if (n > 0)
        {
            left.insert (left.end(), audio.getReadPointer (0), audio.getReadPointer (0) + n);
            right.insert (right.end(), audio.getReadPointer (1), audio.getReadPointer (1) + n);
        }
        return at;
    }
    std::size_t seconds (double s)                          { return process (static_cast<int> (std::lround (s * rate))); }

    void midi (int status, int a, int b, int block = 64)
    {
        juce::MidiBuffer m;
        const juce::uint8 d[3] { static_cast<juce::uint8> (status), static_cast<juce::uint8> (a), static_cast<juce::uint8> (b) };
        m.addEvent (d, (status & 0xF0) == 0xD0 ? 2 : 3, 0);
        process (block, m);
    }
    void on (int note, int velocity = 100)                  { midi (0x90, note, velocity); }
    void off (int note)                                     { midi (0x80, note, 0); }

    // Renders `total` samples in blocks chosen by `blockSize`, with events at their positions.
    template <typename Sizes>
    void play (const std::vector<Midi>& events, int total, Sizes&& blockSize)
    {
        std::size_t next = 0;
        for (int done = 0; done < total;)
        {
            const int n = std::min (total - done, std::max (0, blockSize()));
            juce::MidiBuffer m;
            while (next < events.size() && events[next].at < done + n)
            {
                const auto& e = events[next++];
                const juce::uint8 d[3] { static_cast<juce::uint8> (e.status), static_cast<juce::uint8> (e.a),
                                         static_cast<juce::uint8> (e.b) };
                m.addEvent (d, (e.status & 0xF0) == 0xD0 ? 2 : 3, e.at - done);
            }
            process (n, m);
            done += n;
        }
    }
};

inline bool sameBits (const std::vector<float>& a, const std::vector<float>& b)
{
    return a.size() == b.size() && (a.empty() || std::memcmp (a.data(), b.data(), a.size() * sizeof (float)) == 0);
}

// The controls that can silence a session outright, each at a value that lets it sound.
inline std::vector<std::pair<const char*, float>> soundingPositions()
{
    return { { "l1_on", 1.0f }, { "l1_mute", 0.0f }, { "l1_solo", 0.0f }, { "l2_solo", 0.0f }, { "l3_solo", 0.0f },
             { "l1_arp_on", 0.0f }, { "global_seq_on", 0.0f }, { "l1_delay_on", 0.0f },
             { "l1_key_low", 0.0f }, { "l1_key_high", 127.0f }, { "l1_level", 0.0f } };
}

// A seeded session: random positions for every parameter (ends chosen often), random
// routes and settings.
inline session::Data randomSession (PatchMaker& make, int maximumRoutes = 12)
{
    session::Data d;
    const auto& table = synth::params::table();
    // The pad's two controls and sources came later (Phase 24). They are drawn from their
    // own generator at the end, so `make` gives the same patches as before.
    constexpr int earlierSources = synth::numModSources - 2;
    const auto padX = static_cast<std::size_t> (indexOf ("global_xy_x"));
    for (std::size_t i = 0; i < padX; ++i)
        d.values[i] = synth::params::fromNormalised (table[i], make.between (0.0f, 1.0f));
    // Keep most sessions audible and short enough to hear in a test.
    for (const char* id : { "l1_env1_delay", "l1_env1_hold" })
        if (make.chance (85)) d.values[static_cast<std::size_t> (indexOf (id))] = 0.0f;
    d.values[static_cast<std::size_t> (indexOf ("l1_env1_attack"))] = make.between (0.001f, 0.05f);
    if (make.chance (80)) d.values[static_cast<std::size_t> (indexOf ("global_output_level"))] = make.between (-12.0f, 6.0f);
    if (make.chance (90))
        for (const auto& [id, value] : soundingPositions())
            d.values[static_cast<std::size_t> (indexOf (id))] = value;
    const int routes = make.chance (10) ? synth::numRoutes : make.pick (maximumRoutes + 1);
    for (int r = 0; r < routes; ++r)
    {
        const int layer = make.chance (90) ? 0 : make.pick (synth::numLayers);
        d.routes[static_cast<std::size_t> (layer)][static_cast<std::size_t> (make.pick (synth::numRoutes))] = {
            static_cast<synth::ModSource> (1 + make.pick (earlierSources - 1)),
            static_cast<synth::ModDest> (1 + make.pick (synth::numModDests - 1)),
            make.chance (25) ? static_cast<synth::ModSource> (make.pick (earlierSources)) : synth::ModSource::none };
    }
    // Sometimes drawn waves (one or two frames of noise) and captured snapshots.
    for (auto& wave : d.sound.waves)
        if (make.chance (5))
        {
            auto w = std::make_shared<synth::WaveData>();
            w->samples.resize (static_cast<std::size_t> ((1 + make.pick (2)) * synth::waveFrameSize));
            for (auto& x : w->samples)
                x = static_cast<std::int16_t> (make.pick (65535) - 32767);
            wave = w;
        }
    for (auto& snapshot : d.sound.snapshots)
        if (make.chance (5))
        {
            synth::AudioSession routesOnly;
            synth::ParameterValues other = synth::defaultValues();
            for (std::size_t i = 0; i < padX; ++i)
                other[i] = synth::params::fromNormalised (table[i], make.between (0.0f, 1.0f));
            auto patch = std::make_unique<synth::Patch>();
            synth::buildPatch (*patch, table, other, routesOnly);
            patch->sanitise();
            snapshot.capture (patch->layer);
        }
    d.voicePool = 8 << make.pick (3);
    d.offlineFourTimes = make.chance (50);
    d.screenScale = make.between (0.75f, 2.0f);
    std::uint32_t seed = 2166136261u;
    for (std::size_t i = 0; i < padX; ++i)
        seed = (seed ^ static_cast<std::uint32_t> (static_cast<std::int32_t> (d.values[i] * 1000.0f))) * 16777619u;
    PatchMaker pad (seed);
    for (std::size_t i = padX; i < padX + synth::params::numPadParameters; ++i)
        d.values[i] = synth::params::fromNormalised (table[i], pad.between (0.0f, 1.0f));
    // The tube controls came after the pad; again a generator of their own.
    PatchMaker tube (seed ^ 0x7B3Eu);
    for (std::size_t i = padX + synth::params::numPadParameters; i < table.size(); ++i)
        d.values[i] = synth::params::fromNormalised (table[i], tube.between (0.0f, 1.0f));
    if (pad.chance (50))
        for (auto& route : d.routes[0])
            if (route.source == synth::ModSource::none)
            {
                route = { pad.chance (50) ? synth::ModSource::padX : synth::ModSource::padY,
                          static_cast<synth::ModDest> (1 + pad.pick (synth::numModDests - 1)), synth::ModSource::none };
                break;
            }
    return d;
}

inline void load (SynthProcessor& p, const session::Data& d)
{
    juce::MemoryBlock bytes;
    session::write (d, bytes);
    p.setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
}
} // namespace testutil
