#pragma once
// F03 filters, zero-delay-feedback (trapezoidal) designs.
// All frequencies here are at the processing rate. HOW TO CHANGE the resonance feel:
// edit StateVariableFilter::dampingFor and LadderFilter::feedbackFor (guesses).
#include <cstddef>
#include "synth/FastMath.h"
#include "synth/Math.h"

namespace synth
{
enum class SvfMode : int { lowPass = 0, highPass = 1, bandPass = 2, notch = 3 };
constexpr int numSvfModes = 4;

// Frequency-warped integrator gain.
inline double filterG (double cutoffHz, double sampleRate) noexcept { return fast::tan (pi * cutoffHz / sampleRate); }

inline double limitCutoff (double hz, double sampleRate) noexcept
{
    return clampd (hz, 20.0, std::min (20000.0, 0.45 * sampleRate));
}

// 12 dB/oct state-variable filter. All four outputs are available at once.
class StateVariableFilter
{
public:
    static double dampingFor (double resonance) noexcept          // Q from 0.5 to 25
    {
        return 2.0 * std::exp (clampd (resonance, 0.0, 1.0) * std::log (0.02));
    }

    void reset() noexcept { s1 = s2 = 0.0; }

    void set (double newG, double newK) noexcept
    {
        k = newK;
        a1 = 1.0 / (1.0 + newG * (newG + newK));
        a2 = newG * a1;
        a3 = newG * a2;
    }

    struct Outputs
    {
        double low, high, band, notch;   // band has unity gain at its peak
        // weights: low, high, band, notch
        double mix (const double* w) const noexcept { return w[0] * low + w[1] * high + w[2] * band + w[3] * notch; }
    };

    Outputs process (double x) noexcept
    {
        const double v3 = x - s2;
        const double v1 = a1 * s1 + a2 * v3;
        const double v2 = s2 + a2 * s1 + a3 * v3;
        s1 = limitState (2.0 * v1 - s1);
        s2 = limitState (2.0 * v2 - s2);
        return { v2, x - k * v1 - v2, k * v1, x - k * v1 };
    }

private:
    // Unchanged below 4, then bends smoothly towards 8.
    static double limitState (double s) noexcept
    {
        const double m = std::abs (s);
        if (m <= 4.0)
            return flushTiny (s);
        return std::copysign (4.0 + 4.0 * std::tanh ((m - 4.0) * 0.25), s);
    }

    double s1 = 0.0, s2 = 0.0, a1 = 1.0, a2 = 0.0, a3 = 0.0, k = 2.0;
};

// 24 dB/oct four-stage ladder. Saturates the input and the feedback.
// One linear zero-delay estimate, then saturation. No iteration.
class LadderFilter
{
public:
    static double feedbackFor (double resonance) noexcept { return 4.2 * clampd (resonance, 0.0, 1.0); }

    void reset() noexcept { s[0] = s[1] = s[2] = s[3] = 0.0; }

    void set (double newG, double newK) noexcept
    {
        k = newK;
        h = 1.0 / (1.0 + newG);
        G = newG * h;
    }

    double process (double x) noexcept
    {
        const double G2 = G * G;
        const double G4 = G2 * G2;
        const double stateSum = h * (G2 * G * s[0] + G2 * s[1] + G * s[2] + s[3]);
        const double estimate = (G4 * x + stateSum) / (1.0 + k * G4);
        double u = fast::tanh (x - k * fast::tanh (estimate));
        for (double& state : s)
        {
            const double v = (u - state) * G;
            const double y = v + state;
            state = flushTiny (y + v);
            u = y;
        }
        return u;
    }

private:
    double s[4] {};
    double G = 0.0, h = 1.0, k = 0.0;
};

// The two filters with on/off switches and series or parallel routing.
// Switches are crossfade amounts (0..1) so changes do not click.
class FilterPair
{
public:
    struct Routing
    {
        double svfOn = 1.0, ladderOn = 1.0, series = 1.0;
        double modeWeight[numSvfModes] { 1.0, 0.0, 0.0, 0.0 };
    };

    StateVariableFilter svf;
    LadderFilter ladder;

    void reset() noexcept
    {
        svf.reset();
        ladder.reset();
        lastSvf = lastLadder = 0.0;
    }

    double process (double x, const Routing& r) noexcept
    {
        double svfOut = x;
        if (r.svfOn > 0.0)
            svfOut = svf.process (x).mix (r.modeWeight);
        else
            svf.reset();

        const double seriesFirst = lerp (x, svfOut, r.svfOn);
        double ladderOut = x;
        if (r.ladderOn > 0.0)
            ladderOut = ladder.process (lerp (x, seriesFirst, r.series));
        else
            ladder.reset();

        lastSvf = svfOut;
        lastLadder = ladderOut;

        // Exact end points are used so that a switched-off filter passes audio unchanged.
        if (r.series >= 1.0)
            return lerp (seriesFirst, ladderOut, r.ladderOn);

        const double parallel = r.svfOn * (1.0 - 0.5 * r.ladderOn) * svfOut
                              + r.ladderOn * (1.0 - 0.5 * r.svfOn) * ladderOut
                              + (1.0 - r.svfOn) * (1.0 - r.ladderOn) * x;
        if (r.series <= 0.0)
            return parallel;
        return lerp (parallel, lerp (seriesFirst, ladderOut, r.ladderOn), r.series);
    }

    double svfOutput() const noexcept    { return lastSvf; }     // for tests
    double ladderOutput() const noexcept { return lastLadder; }

private:
    double lastSvf = 0.0, lastLadder = 0.0;
};
} // namespace synth
