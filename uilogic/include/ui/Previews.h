#pragma once
// Static pictures of the current settings. They are drawn from the settings alone: they
// are not a scope and do not show live audio, modulation or key tracking. No JUCE.
#include "synth/Patch.h"

#include <vector>

namespace ui
{
// Two cycles of the ideal waveform (not the anti-aliased audio), -1..+1.
std::vector<float> oscillatorPreview (const synth::OscillatorSettings&, int points);
// Delay, attack, hold, decay, a stretch of sustain, then release, 0..1. The time axis is
// compressed so that short and long stages can both be seen.
std::vector<float> envelopePreview (const synth::EnvelopeSettings&, int points);
// Two cycles, -1..+1. Sample and hold uses a fixed example sequence.
std::vector<float> lfoPreview (synth::LfoWave, int points);

constexpr double responseMinHz = 20.0, responseMaxHz = 20000.0;
constexpr double responseTopDb = 24.0, responseBottomDb = -48.0;
// Small-signal level in dB at the base cutoff, from 20 Hz to 20 kHz on a log axis,
// limited to the range above. filter: 0 state-variable, 1 ladder.
std::vector<float> filterPreview (const synth::LayerSettings&, int filter, int points);

// One cycle of a 220 Hz test tone going into and coming out of the layer's tube stage,
// computed by the stage itself (not a drawing of what it should do). `in` and `out` have
// the same scale. With the tube off, `out` equals `in`.
struct TubeCycle
{
    std::vector<float> in, out;
};
constexpr double tubePreviewHz = 220.0, tubePreviewRate = 88000.0, tubePreviewPeak = 0.25;
TubeCycle tubePreview (const synth::EffectSettings&, int points);
} // namespace ui
