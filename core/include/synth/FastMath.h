#pragma once
// Faster forms of three maths calls that run for every voice on every processing sample:
// the LFO sine, the filter tangent and the saturation tanh.
//
// They are accurate to about the last few digits of a double, not rough approximations.
// tests/FastMathTests.cpp holds each one to a limit against the standard library.
//
// HOW TO CHANGE: edit a formula here, then run the fast_math, filter and aliasing tests.
// They assume IEEE arithmetic: do not build with -ffast-math (or /fp:fast).
#include "synth/Math.h"

#include <cmath>
#include <cstdint>

namespace synth
{
namespace fast
{
// sin (2 pi phase), for phase from 0 to 1.
inline double sin2pi (double phase) noexcept
{
    // Fold onto -1/4 .. +1/4 of a cycle. Both subtractions are exact in these ranges.
    const double cycle = phase > 0.75 ? phase - 1.0 : (phase > 0.25 ? 0.5 - phase : phase);
    const double a = 2.0 * pi * cycle;
    const double z = a * a, z2 = z * z, z4 = z2 * z2;
    // Taylor series up to a^17, grouped so the processor can work on the parts at once.
    const double low  = (-1.0 / 6.0 + z * (1.0 / 120.0)) + z2 * (-1.0 / 5040.0 + z * (1.0 / 362880.0));
    const double high = (-1.0 / 39916800.0 + z * (1.0 / 6227020800.0))
                      + z2 * (-1.0 / 1307674368000.0 + z * (1.0 / 355687428096000.0));
    return a + a * z * (low + z4 * high);
}

// tan (x), for x from -maxTanInput to +maxTanInput. Other values use std::tan.
// A ratio of two polynomials, from the continued fraction of the tangent.
constexpr double maxTanInput = 1.42;        // covers cutoffs up to 0.452 x the sample rate

inline double tan (double x) noexcept
{
    if (! (std::abs (x) <= maxTanInput))
        return std::tan (x);
    const double z = x * x, z2 = z * z, z4 = z2 * z2;
    const double top = (1.0 + z * (-8.0 / 57.0)) + z2 * (7.0 / 1615.0 + z * (-4.0 / 101745.0))
                     + z4 * (1.0 / 11904165.0);
    const double bottom = (1.0 + z * (-9.0 / 19.0)) + z2 * (28.0 / 969.0 + z * (-7.0 / 14535.0))
                        + z4 * (1.0 / 440895.0 + z * (-1.0 / 654729075.0));
    return x * top / bottom;
}

// tanh (x), for any x. Not-a-number stays not-a-number.
inline double tanh (double x) noexcept
{
    const double size = std::abs (x);
    if (! (size < 19.0625))                         // beyond this the answer rounds to 1
        return size >= 19.0625 ? std::copysign (1.0, x) : x;

    // tanh (|x|) = u / (u + 2), where u = e^(2|x|) - 1 = 2^w - 1 and w = 2|x| / ln 2.
    constexpr double twoOverLn2 = 2.8853900817779268, ln2 = 0.69314718055994531;
    const double w = size * twoOverLn2;
    const int whole = static_cast<int> (w + 0.5);   // 0 .. 55
    const double y = (w - whole) * ln2;             // -0.35 .. +0.35
    // e^y - 1, Taylor series up to y^12. Keeping the "- 1" form keeps small x accurate.
    const double y2 = y * y, y4 = y2 * y2, y8 = y4 * y4;
    const double a = (1.0 + y * (1.0 / 2.0)) + y2 * (1.0 / 6.0 + y * (1.0 / 24.0));
    const double b = (1.0 / 120.0 + y * (1.0 / 720.0)) + y2 * (1.0 / 5040.0 + y * (1.0 / 40320.0));
    const double c = (1.0 / 362880.0 + y * (1.0 / 3628800.0)) + y2 * (1.0 / 39916800.0 + y * (1.0 / 479001600.0));
    const double small = y * (a + y4 * b + y8 * c);
    const double scale = static_cast<double> (std::uint64_t (1) << whole);
    const double u = (scale - 1.0) + scale * small;
    return std::copysign (u / (u + 2.0), x);
}
} // namespace fast
} // namespace synth
