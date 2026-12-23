#pragma once
// Small shared helpers. No allocation, locks or I/O.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace synth
{
constexpr double pi = 3.14159265358979323846;

inline double clampd (double v, double lo, double hi) noexcept { return v < lo ? lo : (v > hi ? hi : v); }
inline float  clampf (float v, float lo, float hi) noexcept    { return v < lo ? lo : (v > hi ? hi : v); }

// Exact at t == 0 (returns a), which the filter bypass relies on.
inline double lerp (double a, double b, double t) noexcept { return a + (b - a) * t; }

// Stops slowly decaying states from becoming denormal numbers.
inline double flushTiny (double v) noexcept { return std::abs (v) < 1.0e-20 ? 0.0 : v; }

// Seeded xorshift generator, so noise, phases and sample-and-hold repeat exactly.
class Random
{
public:
    void seed (std::uint64_t s) noexcept
    {
        // splitmix64 step: nearby seeds give unrelated streams; the state is never zero.
        std::uint64_t z = s + 0x9E3779B97F4A7C15ull;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        state = (z ^ (z >> 31)) | 1ull;
    }
    std::uint64_t next() noexcept
    {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return state;
    }
    double unipolar() noexcept { return static_cast<double> (next() >> 11) * (1.0 / 9007199254740992.0); } // [0, 1)
    double bipolar() noexcept  { return 2.0 * unipolar() - 1.0; }                                           // [-1, 1)

private:
    std::uint64_t state = 0x853C49E6748FEA9Bull;
};

// Linear ramp used for the 5 ms control smoothing.
class Ramp
{
public:
    void snap (double v) noexcept { current = target = v; step = 0.0; remaining = 0; }
    void setTarget (double v, int samples) noexcept
    {
        if (v == target)
            return;
        target = v;
        if (samples <= 0) { snap (v); return; }
        step = (target - current) / samples;
        remaining = samples;
    }
    double tick() noexcept
    {
        if (remaining > 0)
            current = (--remaining == 0) ? target : current + step;
        return current;
    }
    double value() const noexcept     { return current; }
    double targetValue() const noexcept { return target; }
    bool   isMoving() const noexcept  { return remaining > 0; }

private:
    double current = 0.0, target = 0.0, step = 0.0;
    int remaining = 0;
};
} // namespace synth
