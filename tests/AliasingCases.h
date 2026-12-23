#pragma once
// The T05 cases (docs/PHASE_1_PLAN.md) and the D107 limit, shared by the test and the report.
#include "Spectrum.h"

namespace testutil::t05
{
// D107, approved 26 November 2026. Chosen after measuring; not judged by ear.
// Do not change it without the owner's approval.
constexpr double limitDb = -35.0;

struct Shape { const char* name; synth::Waveform wave; float shape, width; };
inline const Shape shapes[] = { { "Saw", synth::Waveform::saw, 0.0f, 0.5f }, { "Pulse 50%", synth::Waveform::pulse, 0.0f, 0.5f },
                                { "Pulse 5%", synth::Waveform::pulse, 0.0f, 0.05f }, { "Triangle, shape 0%", synth::Waveform::triangle, 0.0f, 0.5f },
                                { "Triangle, shape 100%", synth::Waveform::triangle, 1.0f, 0.5f } };
// The plan names no waveform for the synced oscillator, so all of these are judged.
inline const Shape* const syncFollowers[] = { &shapes[0], &shapes[1], &shapes[3] };

// ratio 0: oscillator 1 alone. Otherwise oscillator 2 at that ratio, synced to a silent oscillator 1.
inline SpectrumResult measure (const Shape& s, int note, double ratio, double rate, int factor)
{
    auto p = cleanPatch (s.wave);
    auto& o = p.layer[0].osc[ratio > 0.0 ? 1 : 0];
    if (ratio > 0.0)
    {
        p.layer[0].osc[0].level = 0.0f;
        o.level = 0.7f;
        o.sync = true;
        o.octave = 1;
        o.semitones = static_cast<float> (12.0 * std::log2 (ratio) - 12.0);
    }
    o.wave = s.wave;
    o.shape = s.shape;
    o.width = s.width;
    Rig rig (p, rate, factor);
    rig.on (note, 127);
    rig.seconds (0.25);
    const auto from = rig.render (static_cast<int> (fftSize));
    std::vector<double> y (rig.left.begin() + static_cast<std::ptrdiff_t> (from), rig.left.end());
    return analyse (y, noteHz (note), rate);
}
} // namespace testutil::t05
