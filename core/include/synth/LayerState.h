#pragma once
// Audio-thread state shared by all voices of one layer: smoothed controls and routes.
#include <cstddef>
#include "synth/Math.h"
#include "synth/Patch.h"

#include <array>

namespace synth
{
// Continuous controls that use the 5 ms ramp.
namespace control
{
    enum Id : int
    {
        semitones = 0,                  // + oscillator index
        shape = semitones + numOscillators,
        width = shape + numOscillators,
        level = width + numOscillators,
        noise = level + numOscillators,
        drive,
        svfCutoff,                      // log2 of Hz
        svfResonance, svfKeyTracking, svfEnvelope,
        ladderCutoff,                   // log2 of Hz
        ladderResonance, ladderKeyTracking, ladderEnvelope,
        series, svfOn, ladderOn,
        svfWeight,                      // + mode index
        sustain = svfWeight + numSvfModes,
        velocitySensitivity = sustain + numEnvelopes,
        detune,
        lfoRate,                        // log2 of Hz, + LFO index
        position = lfoRate + numLfos,   // F11, + oscillator index
        fmAmount = position + numOscillators,                  // F12, + oscillator index
        svfFm = fmAmount + numOscillators,
        ladderFm,
        count
    };
}

struct RouteState
{
    Route active {};       // identity in use (its depth field is not used)
    Route pending {};      // identity waiting for the old depth to reach zero
    Ramp  depth;
    bool  swapping = false;
};

// A live route in the short form the voice loop reads for every sample.
struct LiveRoute
{
    int slot = 0, source = 0, dest = 0;
    int via = 0;                 // 0 (none) = full depth
    bool viaTwoSided = false;    // a -1..+1 controller, mapped to 0..1
};

struct LiveRouteList
{
    std::array<LiveRoute, numRoutes> items {};
    int count = 0;
    const LiveRoute* begin() const noexcept { return items.data(); }
    const LiveRoute* end() const noexcept   { return items.data() + count; }
};

class LayerState
{
public:
    LayerSettings settings {};
    std::array<EnvelopeRates, numEnvelopes> envelopeRates {};
    std::array<Ramp, control::count> ramps {};
    std::array<RouteState, numRoutes> routes {};
    // The live routes, split by when the voice needs them. Slot order is kept inside each
    // list, so sums are added in the same order as the slots.
    LiveRouteList lfoRateRoutes, otherRoutes;

    double value (int id) const noexcept { return ramps[static_cast<std::size_t> (id)].value(); }

    // rampSamples == 0 means "take the new values immediately".
    void apply (const LayerSettings& next, double sampleRate, int rampSamples) noexcept
    {
        settings = next;
        for (int e = 0; e < numEnvelopes; ++e)
            envelopeRates[static_cast<std::size_t> (e)].set (settings.env[static_cast<std::size_t> (e)], sampleRate);

        const auto set = [this, rampSamples] (int id, double v)
        {
            auto& r = ramps[static_cast<std::size_t> (id)];
            if (rampSamples == 0) r.snap (v);
            else r.setTarget (v, rampSamples);
        };
        for (int o = 0; o < numOscillators; ++o)
        {
            const auto& s = settings.osc[static_cast<std::size_t> (o)];
            set (control::semitones + o, s.semitones);
            set (control::shape + o, s.shape);
            set (control::width + o, s.width);
            set (control::level + o, s.level);
            set (control::position + o, s.position);
            set (control::fmAmount + o, s.fmAmount);
        }
        set (control::svfFm, settings.svf.fmAmount);
        set (control::ladderFm, settings.ladder.fmAmount);
        set (control::noise, settings.noiseLevel);
        set (control::drive, settings.drive);
        set (control::svfCutoff, std::log2 (static_cast<double> (settings.svf.cutoffHz)));
        set (control::svfResonance, settings.svf.resonance);
        set (control::svfKeyTracking, settings.svf.keyTracking);
        set (control::svfEnvelope, settings.svf.envelopeAmount);
        set (control::ladderCutoff, std::log2 (static_cast<double> (settings.ladder.cutoffHz)));
        set (control::ladderResonance, settings.ladder.resonance);
        set (control::ladderKeyTracking, settings.ladder.keyTracking);
        set (control::ladderEnvelope, settings.ladder.envelopeAmount);
        set (control::series, settings.parallel ? 0.0 : 1.0);
        set (control::svfOn, settings.svf.on ? 1.0 : 0.0);
        set (control::ladderOn, settings.ladder.on ? 1.0 : 0.0);
        for (int m = 0; m < numSvfModes; ++m)
            set (control::svfWeight + m, m == static_cast<int> (settings.svfMode) ? 1.0 : 0.0);
        for (int e = 0; e < numEnvelopes; ++e)
            set (control::sustain + e, settings.env[static_cast<std::size_t> (e)].sustain);
        set (control::velocitySensitivity, settings.velocitySensitivity);
        set (control::detune, settings.detuneCents);
        for (int l = 0; l < numLfos; ++l)
            set (control::lfoRate + l, std::log2 (static_cast<double> (settings.lfo[static_cast<std::size_t> (l)].rateHz)));

        applyRoutes (rampSamples);
        controlSamplesLeft = rampSamples;
        routeSamplesLeft = rampSamples;
    }

    // Once per processing sample.
    void tick (int rampSamples) noexcept
    {
        if (controlSamplesLeft > 0)
        {
            --controlSamplesLeft;
            for (auto& r : ramps)
                r.tick();
        }
        if (routeSamplesLeft > 0)
        {
            bool swapDue = false;
            for (const auto* list : { &lfoRateRoutes, &otherRoutes })
                for (const LiveRoute& live : *list)
                {
                    RouteState& r = routes[static_cast<std::size_t> (live.slot)];
                    r.depth.tick();
                    swapDue = swapDue || (r.swapping && ! r.depth.isMoving());
                }
            // A finished fade-out swaps at once: new patches may keep restarting the countdown.
            if (--routeSamplesLeft == 0 || swapDue)
                finishRouteRamps (rampSamples);
        }
    }

private:
    static bool isUsed (const Route& r) noexcept { return r.source != ModSource::none && r.dest != ModDest::none; }
    static bool sameIdentity (const Route& a, const Route& b) noexcept
    {
        return a.source == b.source && a.dest == b.dest && a.via == b.via;
    }

    // A changed source or destination first fades the old depth out, so it does not click.
    void applyRoutes (int rampSamples) noexcept
    {
        for (int i = 0; i < numRoutes; ++i)
        {
            const Route& next = settings.routes[static_cast<std::size_t> (i)];
            RouteState& st = routes[static_cast<std::size_t> (i)];
            const double target = isUsed (next) ? static_cast<double> (next.depth) : 0.0;

            if (rampSamples == 0)
            {
                st.active = next;
                st.swapping = false;
                st.depth.snap (target);
            }
            else if (st.swapping && sameIdentity (st.pending, next))
            {
                st.pending = next;              // keep fading out; do not restart the fade
            }
            else if (sameIdentity (st.active, next))
            {
                st.swapping = false;
                st.depth.setTarget (target, rampSamples);
            }
            else if (st.depth.value() == 0.0)
            {
                st.active = next;
                st.swapping = false;
                st.depth.snap (0.0);
                st.depth.setTarget (target, rampSamples);
            }
            else
            {
                st.pending = next;
                st.swapping = true;
                st.depth.snap (st.depth.value());
                st.depth.setTarget (0.0, rampSamples);
            }
        }
        rebuildLiveRoutes();
    }

    void finishRouteRamps (int rampSamples) noexcept
    {
        bool again = false;
        for (auto& st : routes)
        {
            if (st.swapping && ! st.depth.isMoving())
            {
                st.active = st.pending;
                st.swapping = false;
                st.depth.setTarget (isUsed (st.active) ? static_cast<double> (st.active.depth) : 0.0, rampSamples);
            }
            again = again || st.depth.isMoving();
        }
        routeSamplesLeft = again ? rampSamples : 0;
        rebuildLiveRoutes();
    }

    // Must be called after any change to a route's `active` source, destination or via.
    void rebuildLiveRoutes() noexcept
    {
        lfoRateRoutes.count = otherRoutes.count = 0;
        for (int i = 0; i < numRoutes; ++i)
        {
            const auto& st = routes[static_cast<std::size_t> (i)];
            if (! (st.swapping || st.depth.isMoving() || (isUsed (st.active) && st.depth.value() != 0.0)))
                continue;
            const bool toLfoRate = st.active.dest >= ModDest::lfo1Rate && st.active.dest <= ModDest::lfo4Rate;
            auto& list = toLfoRate ? lfoRateRoutes : otherRoutes;
            list.items[static_cast<std::size_t> (list.count++)]
                = { i, static_cast<int> (st.active.source), static_cast<int> (st.active.dest),
                    static_cast<int> (st.active.via), isTwoSided (st.active.via) };
        }
    }

    int controlSamplesLeft = 0, routeSamplesLeft = 0;
};
} // namespace synth
