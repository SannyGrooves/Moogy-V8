// The faster maths in FastMath.h against the standard library, over the ranges the
// engine uses and at the special values. The limits are the builder's own; they are
// not among the approved tolerances.
#include "TestHarness.h"

#include "synth/FastMath.h"
#include "synth/Filters.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace
{
    // On x86 with GCC or Clang this is more precise than double. Elsewhere it may be double.
    const long double longPi = 3.141592653589793238462643383279502884L;

    constexpr double sinLimit  = 1.0e-13;     // absolute
    constexpr double tanLimit  = 1.0e-14;     // relative
    constexpr double tanhLimit = 1.0e-14;     // relative

    double relativeError (double got, long double want)
    {
        if (want == 0.0L)
            return got == 0.0 ? 0.0 : 1.0;
        return static_cast<double> (std::abs ((static_cast<long double> (got) - want) / want));
    }
}

TEST_CASE (sine_matches_over_a_whole_cycle)
{
    double worst = 0.0;
    constexpr int steps = 4000000;
    for (int i = 0; i <= steps; ++i)
    {
        const double p = static_cast<double> (i) / steps;
        const long double want = std::sin (2.0L * longPi * static_cast<long double> (p));
        worst = std::max (worst, static_cast<double> (std::abs (static_cast<long double> (synth::fast::sin2pi (p)) - want)));
    }
    std::printf ("  worst sine error %.3g (limit %.3g)\n", worst, sinLimit);
    CHECK (worst <= sinLimit);
    CHECK (synth::fast::sin2pi (0.0) == 0.0);
    CHECK (synth::fast::sin2pi (0.25) <= 1.0 + sinLimit);
    CHECK (std::isnan (synth::fast::sin2pi (std::numeric_limits<double>::quiet_NaN())));
}

TEST_CASE (tangent_matches_over_the_filter_range)
{
    double worst = 0.0;
    constexpr int steps = 4000000;
    for (int i = -steps; i <= steps; ++i)
    {
        const double x = synth::fast::maxTanInput * static_cast<double> (i) / steps;
        worst = std::max (worst, relativeError (synth::fast::tan (x), std::tan (static_cast<long double> (x))));
    }
    for (double x = 1.0e-12; x < 0.1; x *= 1.001)
        worst = std::max (worst, relativeError (synth::fast::tan (x), std::tan (static_cast<long double> (x))));
    std::printf ("  worst relative tangent error %.3g (limit %.3g)\n", worst, tanLimit);
    CHECK (worst <= tanLimit);
    CHECK (synth::fast::tan (0.0) == 0.0);
    CHECK (std::isnan (synth::fast::tan (std::numeric_limits<double>::quiet_NaN())));
    // Outside the formula's range the standard function is used.
    CHECK (synth::fast::tan (1.5) == std::tan (1.5));
    CHECK (synth::fast::tan (-1.5) == std::tan (-1.5));
}

TEST_CASE (every_filter_cutoff_stays_inside_the_tangent_formula)
{
    for (double rate : { 8000.0, 44100.0, 88200.0, 96000.0, 192000.0, 768000.0, 3072000.0 })
        for (double hz : { 0.0, 20.0, 1000.0, 20000.0, 1.0e9 })
            CHECK (synth::pi * synth::limitCutoff (hz, rate) / rate <= synth::fast::maxTanInput);
}

TEST_CASE (tanh_matches_for_small_and_large_inputs)
{
    double worst = 0.0, largest = 0.0;
    const auto check = [&] (double x)
    {
        const double got = synth::fast::tanh (x);
        worst = std::max (worst, relativeError (got, std::tanh (static_cast<long double> (x))));
        largest = std::max (largest, std::abs (got));
    };
    constexpr int steps = 4000000;
    for (int i = -steps; i <= steps; ++i)
        check (25.0 * static_cast<double> (i) / steps);
    for (double x = 1.0e-300; x < 1.0e3; x *= 1.002)
    {
        check (x);
        check (-x);
    }
    std::printf ("  worst relative tanh error %.3g (limit %.3g), largest result %.17g\n", worst, tanhLimit, largest);
    CHECK (worst <= tanhLimit);
    CHECK (largest <= 1.0);                 // the ladder relies on a bounded result
}

TEST_CASE (tanh_special_values)
{
    const double inf = std::numeric_limits<double>::infinity();
    CHECK (synth::fast::tanh (0.0) == 0.0 && ! std::signbit (synth::fast::tanh (0.0)));
    CHECK (synth::fast::tanh (-0.0) == 0.0 && std::signbit (synth::fast::tanh (-0.0)));
    CHECK (synth::fast::tanh (inf) == 1.0);
    CHECK (synth::fast::tanh (-inf) == -1.0);
    CHECK (synth::fast::tanh (1.0e300) == 1.0);
    CHECK (std::isnan (synth::fast::tanh (std::numeric_limits<double>::quiet_NaN())));
    for (double x = 0.001; x < 30.0; x += 0.0137)
        CHECK (synth::fast::tanh (-x) == -synth::fast::tanh (x));
}

int main() { return testing_::runAll(); }
