// Phase 1: F03 filters. Includes the approved response test (D028) and T06.
#include "TestHarness.h"
#include "TestUtil.h"

#include <complex>

using namespace testutil;
using synth::FilterPair;
using synth::LadderFilter;
using synth::StateVariableFilter;

namespace
{
    enum class Kind { low, high, band, notch, ladder };

    // Independent reference: the analogue prototype, evaluated at the bilinear-warped
    // frequency. It deliberately shares no code with the filters.
    double referenceGain (Kind kind, double f, double fc, double fs, double res)
    {
        const std::complex<double> s (0.0, std::tan (3.14159265358979323846 * f / fs) / std::tan (3.14159265358979323846 * fc / fs));
        if (kind == Kind::ladder)
        {
            const auto stage = 1.0 / (1.0 + s);
            const auto four = stage * stage * stage * stage;
            return std::abs (four / (1.0 + 4.2 * res * four));
        }
        const double damping = 2.0 * std::pow (0.02, res);
        const auto bottom = s * s + damping * s + 1.0;
        switch (kind)
        {
            case Kind::low:   return std::abs (1.0 / bottom);
            case Kind::high:  return std::abs (s * s / bottom);
            case Kind::band:  return std::abs (damping * s / bottom);
            case Kind::notch:
            case Kind::ladder:
            default:          return std::abs ((s * s + 1.0) / bottom);
        }
    }

    double measuredGain (Kind kind, double f, double fc, double fs, double res)
    {
        StateVariableFilter svf;
        LadderFilter ladder;
        const double g = synth::filterG (fc, fs);
        svf.set (g, StateVariableFilter::dampingFor (res));
        ladder.set (g, LadderFilter::feedbackFor (res));

        const double amplitude = 0.001;                                      // -60 dBFS
        // Long enough for the slowest case: the ladder at 90% and a low cutoff.
        const double decayPerSecond = 2.0 * synth::pi * fc * (kind == Kind::ladder ? 1.0 - std::pow (4.2 * res, 0.25) / std::sqrt (2.0)
                                                                                   : std::pow (0.02, res));
        const long settle = static_cast<long> (fs * std::max (0.05, 14.0 / std::min (decayPerSecond, 2.0 * synth::pi * fc * 0.7)));
        const long length = static_cast<long> (fs * std::max (0.05, 24.0 / f));
        const double w = 2.0 * synth::pi * f / fs;

        std::complex<double> out = 0.0, in = 0.0;
        for (long n = 0; n < settle + length; ++n)
        {
            const double x = amplitude * std::sin (w * static_cast<double> (n));
            double y = 0.0;
            if (kind == Kind::ladder)
                y = ladder.process (x);
            else
            {
                const auto o = svf.process (x);
                y = kind == Kind::low ? o.low : (kind == Kind::high ? o.high : (kind == Kind::band ? o.band : o.notch));
            }
            if (n >= settle)
            {
                const double window = 0.5 - 0.5 * std::cos (2.0 * synth::pi * static_cast<double> (n - settle) / static_cast<double> (length));
                const auto phasor = std::polar (window, -w * static_cast<double> (n));
                out += y * phasor;
                in += x * phasor;
            }
        }
        return std::abs (out) / std::abs (in);
    }
}

TEST_CASE (linear_response_within_half_db)
{
    double worst[5] {};
    int points = 0;
    for (double fs : { 88200.0, 96000.0, 192000.0, 384000.0 })
        for (auto kind : { Kind::low, Kind::high, Kind::band, Kind::notch, Kind::ladder })
            for (double fc : { 100.0, 1000.0, 5000.0, 15000.0 })
                for (double res : { 0.0, 0.5, 0.9 })
                {
                    const double top = std::min (10000.0, fs / 4.0);
                    std::vector<double> frequencies;
                    for (int i = 0; i <= 10; ++i)
                        frequencies.push_back (20.0 * std::pow (top / 20.0, i / 10.0));
                    for (double ratio : { 0.5, 0.9, 1.1, 2.0 })
                        if (fc * ratio >= 20.0 && fc * ratio <= top)
                            frequencies.push_back (fc * ratio);
                    for (double f : frequencies)
                    {
                        const double expected = referenceGain (kind, f, fc, fs, res);
                        if (expected <= 0.001)          // only where the reference is above -60 dB
                            continue;
                        const double error = std::abs (toDb (measuredGain (kind, f, fc, fs, res)) - toDb (expected));
                        auto& w = worst[static_cast<int> (kind)];
                        w = std::max (w, std::isfinite (error) ? error : 1.0e9);
                        ++points;
                    }
                }
    std::printf ("  %d points; worst error dB: LP %.4f  HP %.4f  BP %.4f  notch %.4f  ladder %.4f\n",
                 points, worst[0], worst[1], worst[2], worst[3], worst[4]);
    CHECK (points > 1000);
    for (double w : worst)
        CHECK (w <= 0.5);
}

TEST_CASE (switched_off_filters_pass_audio_exactly)
{
    FilterPair pair;
    pair.svf.set (synth::filterG (300.0, 96000.0), 0.1);
    pair.ladder.set (synth::filterG (300.0, 96000.0), 3.0);
    synth::Random r;
    r.seed (2);
    for (double series : { 1.0, 0.0 })
    {
        FilterPair::Routing routing;
        routing.svfOn = routing.ladderOn = 0.0;
        routing.series = series;
        for (int i = 0; i < 10000; ++i)
        {
            const double x = r.bipolar() * 3.0;
            CHECK (pair.process (x, routing) == x);
        }
    }
}

TEST_CASE (series_and_parallel_combine_as_defined)
{
    const double fs = 96000.0, g = synth::filterG (800.0, fs);
    StateVariableFilter a;
    LadderFilter b, bAfterA;
    FilterPair series, parallel, onlySvf;
    a.set (g, 0.5);
    b.set (g, 2.0);
    bAfterA.set (g, 2.0);
    for (auto* p : { &series, &parallel, &onlySvf })
    {
        p->svf.set (g, 0.5);
        p->ladder.set (g, 2.0);
    }
    FilterPair::Routing inSeries, inParallel, one;
    inParallel.series = 0.0;
    one.series = 0.0;
    one.ladderOn = 0.0;
    synth::Random r;
    r.seed (9);
    for (int i = 0; i < 20000; ++i)
    {
        const double x = r.bipolar() * 0.5;
        const double first = a.process (x).low;
        const double direct = b.process (x);
        CHECK (std::abs (series.process (x, inSeries) - bAfterA.process (first)) < 1.0e-12);
        CHECK (std::abs (parallel.process (x, inParallel) - 0.5 * (first + direct)) < 1.0e-12);
        CHECK (std::abs (onlySvf.process (x, one) - first) < 1.0e-12);
    }
}

TEST_CASE (only_the_ladder_self_oscillates)
{
    const double fs = 96000.0, g = synth::filterG (1000.0, fs);
    StateVariableFilter svf;
    LadderFilter ladder;
    svf.set (g, StateVariableFilter::dampingFor (1.0));
    ladder.set (g, LadderFilter::feedbackFor (1.0));
    svf.process (1.0);
    ladder.process (1.0);
    double svfLate = 0.0, ladderLate = 0.0;
    for (int i = 0; i < static_cast<int> (fs * 3); ++i)
    {
        const double a = svf.process (0.0).low, b = ladder.process (0.0);
        if (i > static_cast<int> (fs * 2))
        {
            svfLate = std::max (svfLate, std::abs (a));
            ladderLate = std::max (ladderLate, std::abs (b));
        }
    }
    CHECK (svfLate < 1.0e-6);
    CHECK (ladderLate > 0.05 && ladderLate < 2.0);
}

// T06: full resonance, fast cutoff movement, all rates, all modes, both routings.
TEST_CASE (t06_bounded_resonance_and_recovery)
{
    double worstSvf = 0.0, worstLadder = 0.0, worstSvfTail = 0.0, worstLadderTail = 0.0;
    bool finite = true;
    for (double host : hostRates)
        for (int mode = 0; mode < synth::numSvfModes; ++mode)
            for (double series : { 1.0, 0.0 })
                for (int motion = 0; motion < 2; ++motion)           // sine sweep, square jumps
                {
                    const double fs = 2.0 * host;
                    FilterPair pair;
                    FilterPair::Routing routing;
                    routing.series = series;
                    routing.modeWeight[0] = 0.0;
                    routing.modeWeight[mode] = 1.0;
                    synth::Random r;
                    r.seed (static_cast<std::uint64_t> (mode + 1));
                    double sawPhase = 0.0, sweepPhase = 0.0, cutoff = 1000.0;
                    const long total = static_cast<long> (10.0 * fs);
                    for (long n = 0; n < total; ++n)
                    {
                        const double progress = static_cast<double> (n) / static_cast<double> (total);
                        sweepPhase += 0.5 * std::pow (2000.0, progress) / fs;      // 0.5 Hz rising to 1 kHz
                        sweepPhase -= std::floor (sweepPhase);
                        const double position = motion == 0 ? 0.5 + 0.5 * std::sin (2.0 * synth::pi * sweepPhase)
                                                            : (sweepPhase < 0.5 ? 0.0 : 1.0);
                        cutoff = synth::limitCutoff (20.0 * std::pow (1000.0, position), fs);
                        const double g = synth::filterG (cutoff, fs);
                        pair.svf.set (g, StateVariableFilter::dampingFor (1.0));
                        pair.ladder.set (g, LadderFilter::feedbackFor (1.0));
                        sawPhase += 110.0 / fs;
                        sawPhase -= std::floor (sawPhase);
                        const double x = 0.5 * (2.0 * sawPhase - 1.0) + 0.5 * r.bipolar();
                        const double y = pair.process (x, routing);
                        finite = finite && std::isfinite (y);
                        worstSvf = std::max (worstSvf, std::abs (pair.svfOutput()));
                        worstLadder = std::max (worstLadder, std::abs (pair.ladderOutput()));
                    }
                    // Recovery: no input, cutoff held at 100 Hz, SVF 100%, ladder 90%.
                    const double g = synth::filterG (100.0, fs);
                    pair.svf.set (g, StateVariableFilter::dampingFor (1.0));
                    pair.ladder.set (g, LadderFilter::feedbackFor (0.9));
                    FilterPair::Routing apart = routing;
                    apart.series = 0.0;                              // judge each filter on its own
                    for (long n = 0; n < static_cast<long> (5.5 * fs); ++n)
                    {
                        pair.process (0.0, apart);
                        if (n >= static_cast<long> (5.0 * fs))
                        {
                            worstSvfTail = std::max (worstSvfTail, std::abs (pair.svfOutput()));
                            worstLadderTail = std::max (worstLadderTail, std::abs (pair.ladderOutput()));
                        }
                    }
                }
    std::printf ("  peak output: state-variable %.3f, ladder %.3f (limit 16)\n", worstSvf, worstLadder);
    std::printf ("  after 5 s: state-variable %.1f dBFS, ladder %.1f dBFS (limit -60)\n", toDb (worstSvfTail), toDb (worstLadderTail));
    CHECK (finite);
    CHECK (worstSvf <= 16.0);
    CHECK (worstLadder <= 16.0);
    CHECK (worstSvfTail < 0.001);
    CHECK (worstLadderTail < 0.001);
}

int main() { return testing_::runAll(); }
