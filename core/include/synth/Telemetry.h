#pragma once
// Phase 4: one small, fixed-size picture of what the engine is doing, for the screen.
// The audio thread fills it from values the sound already uses (nothing is calculated for
// the sound a second time) and only while the screen asks for it (docs/PHASE_4_PLAN.md).
#include "synth/Patch.h"

#include <array>
#include <type_traits>

namespace synth
{
constexpr int numShownSources = numEnvelopes + numLfos;

struct DisplaySnapshot
{
    int  layer = 0;                      // the layer these voice values belong to
    bool voice = false;                  // false: no voice, so no marks or bars
    // By ModDest. Units: oscillator pitch in semitones (the set frequency plus routes);
    // shape, width, levels, resonances, position and FM 0..1; cutoffs in Hz; amp level as
    // a gain 0..2; pan -1..1; LFO rates in Hz.
    std::array<float, numModDests> destination {};
    std::array<float, numShownSources> source {};        // envelopes 0..1, LFOs -1..1
    std::array<float, numRoutes> route {};               // source x depth x controller, -1..1
    std::array<float, numLfos> lfoHz {};                 // the speed in use
    // The output multiband compressor (the last stage): each band's gain reduction and the
    // output peak, both held and falling by 20 dB each second.
    std::array<float, numMultibandBands> multibandReductionDb {};   // 0 or more
    float outputPeakDb = -100.0f;        // dBFS; -100 is silence
    bool  multibandOn = false, multibandAuto = true;
    float modWheel = 0.0f, pitchBend = 0.0f;     // F22: where the wheels were last put
    // F19, F17, F18
    float tempo = 120.0f;
    int   clockInUse = 0;                // ClockSource: host, midi or internal
    bool  midiClockPresent = false, transportRunning = false;
    std::array<int, numLayers> arpStep { { -1, -1, -1 } };
    int   sequencerStep = -1;
    std::array<float, numLayers> delaySeconds {};
    std::array<int, numLayers> delayHalvings {};
    unsigned counter = 0;                // goes up with every snapshot
};
static_assert (std::is_trivially_copyable<DisplaySnapshot>::value, "must stay plain data");
} // namespace synth
