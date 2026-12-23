#pragma once
// F04 low-frequency oscillator, -1 to +1. Restarts at note-on. Tempo sync, no song position.
#include "synth/FastMath.h"
#include "synth/Math.h"

namespace synth
{
enum class LfoWave : int { sine = 0, triangle, saw, ramp, square, sampleAndHold };
constexpr int numLfoWaves = 6;

constexpr double minLfoHz = 0.01, maxLfoHz = 1000.0;
constexpr double minTempo = 20.0, maxTempo = 300.0, defaultTempo = 120.0;

// Lengths in quarter notes. A bar always counts as 4 quarters.
// HOW TO CHANGE the sync list: add entries at the END (saved patches store the index).
constexpr double syncQuarters[] = {
    32.0, 16.0, 8.0, 4.0,                                   // 8, 4, 2, 1 bars
    2.0, 1.0, 0.5, 0.25, 0.125, 0.0625,                     // 1/2 to 1/64
    3.0, 1.5, 0.75, 0.375, 0.1875,                          // dotted 1/2 to 1/32
    4.0 / 3.0, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0, 1.0 / 12.0  // triplet 1/2 to 1/32
};
constexpr int numSyncDivisions = static_cast<int> (sizeof (syncQuarters) / sizeof (syncQuarters[0]));

inline double syncedLfoHz (int division, double tempoBpm) noexcept
{
    const int i = division < 0 ? 0 : (division >= numSyncDivisions ? numSyncDivisions - 1 : division);
    return clampd (tempoBpm, minTempo, maxTempo) / 60.0 / syncQuarters[i];
}

class Lfo
{
public:
    void reset (std::uint64_t seed) noexcept
    {
        random.seed (seed);
        phase = 0.0;
        held = random.bipolar();
        wobble.seed (seed ^ 0x5649425241544Full);        // a second stream: F04 values keep theirs
        vary();
    }

    // F13: this cycle's own speed and size. With variation 0 both are exactly 1.
    double speedFactor (double variation) noexcept
    {
        if (variation <= 0.0)
            return 1.0;
        const double octaves = 0.5 * variation * speedDraw;
        if (octaves != cachedOctaves)
        {
            cachedOctaves = octaves;
            cachedSpeed = std::exp2 (octaves);
        }
        return cachedSpeed;
    }
    double sizeFactor (double variation) const noexcept { return 1.0 - 0.5 * variation * sizeDraw; }

    // Note-on: restart the cycle and pick a new sample-and-hold value.
    void restart() noexcept
    {
        phase = 0.0;
        held = random.bipolar();
        vary();
    }

    double value (LfoWave wave) const noexcept
    {
        switch (wave)
        {
            case LfoWave::sine:     return fast::sin2pi (phase);
            case LfoWave::triangle: // starts at 0 and rises, like the sine
                return phase < 0.25 ? 4.0 * phase : (phase < 0.75 ? 2.0 - 4.0 * phase : 4.0 * phase - 4.0);
            case LfoWave::saw:      return 1.0 - 2.0 * phase;
            case LfoWave::ramp:     return 2.0 * phase - 1.0;
            case LfoWave::square:   return phase < 0.5 ? 1.0 : -1.0;
            case LfoWave::sampleAndHold:
            default:                return held;
        }
    }

    // Call after reading value().
    void advance (double increment) noexcept
    {
        phase += increment;
        if (phase >= 1.0)
        {
            phase -= std::floor (phase);
            held = random.bipolar();
            vary();
        }
    }

private:
    void vary() noexcept
    {
        speedDraw = wobble.bipolar();
        sizeDraw = wobble.unipolar();
    }

    Random random, wobble;
    double phase = 0.0, held = 0.0, speedDraw = 0.0, sizeDraw = 0.0, cachedOctaves = 0.0, cachedSpeed = 1.0;
};
} // namespace synth
