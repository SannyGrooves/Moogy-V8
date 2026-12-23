#pragma once
// The tube saturation stage (docs/TUBE_AND_FINAL_PLAN.md). One per layer, at the voice
// rate, after the two filters. Every voicing is this synth's own shape. Some are labelled
// with general valve type numbers, but no valve was measured or modelled. Every number
// here is a guess, not judged by ear.
// HOW TO CHANGE a voicing: edit its row in tubeVoicings, then run the `tube` tests: the
// words in its description are checked against measurements.
// Many drive, bias and ceiling values were fitted by a search until the measured
// harmonics matched the description. They were not judged by ear.
// A new voicing goes at the END, with a matching entry in the choice list in
// Parameters.cpp. Never reorder either list (D016).
#include "synth/FastMath.h"
#include "synth/Math.h"

#include <array>
#include <cmath>

namespace synth
{
constexpr int numTubeVoicings = 20;               // the choice list adds "Off" before them
constexpr float maxTubeSaturation = 2.0f;         // 200%

enum class TubeKnee { soft, round, hard };

struct TubeVoicing
{
    const char* description;      // shown on screen; TU07 checks its words
    int stages;                   // 1..3
    TubeKnee knee;
    double lowGain, midGain, highGain;  // drive into stage 1 at Saturation 0%, 100% and 200%
    double nextGain;              // drive into stages 2 and 3
    double bias;                  // moves the resting point: even harmonics
    double upper, lower;          // ceiling of each half
    double toneDb;                // fixed shelf above 2 kHz: + brighter, - darker
    double couplingHz;            // high-pass between stages
    double sag;                   // 0 none: loud passages lower the drive for a moment
};

inline constexpr std::array<TubeVoicing, numTubeVoicings> tubeVoicings { {
    // description, stages, knee, lowGain, midGain, highGain, nextGain, bias, upper, lower, tone, coupling, sag
    // 1 Clean
    { "Light drive, even and odd.",                        1, TubeKnee::soft, 0.201, 0.693, 1.109, 1.0, 0.032, 0.990, 1.000, 0.0, 20.0, 0.0 },
    // 2 Subtle
    { "Light drive, even-led.",                            1, TubeKnee::round, 0.25, 0.806, 1.774, 1.0, 0.22, 1.00, 0.95, 0.0, 20.0, 0.0 },
    // 3 Warm
    { "Light drive, even-led, darker.",                    1, TubeKnee::soft, 0.30, 0.980, 2.156, 1.0, 0.32, 1.00, 0.85, -3.0, 20.0, 0.0 },
    // 4 Tube ECC83
    { "Heavy drive, even-led.",                            1, TubeKnee::round, 0.184, 2.664, 4.262, 1.0, 0.573, 0.650, 0.450, 0.0, 20.0, 0.0 },
    // 5 Russian Tube
    { "Medium drive, even and odd, darker.",               1, TubeKnee::round, 0.515, 4.147, 6.635, 1.0, 0.260, 0.921, 0.762, -2.5, 20.0, 0.0 },
    // 6 NOS Tube
    { "Light drive, even-led, brighter.",                  1, TubeKnee::soft, 0.28, 0.917, 2.016, 1.0, 0.36, 1.10, 0.85, 1.8, 20.0, 0.0 },
    // 7 Tube ECC81
    { "Medium drive, even and odd, brighter.",             1, TubeKnee::round, 0.382, 3.501, 5.601, 1.0, 0.174, 0.752, 0.770, 3.0, 20.0, 0.0 },
    // 8 Tube ECC82
    { "Light drive, even-led.",                            1, TubeKnee::round, 0.215, 0.700, 1.119, 1.0, 0.585, 0.830, 0.903, 0.0, 20.0, 0.0 },
    // 9 Tube ECC88
    { "Light drive, odd-led, brighter.",                   1, TubeKnee::hard, 0.713, 2.169, 3.470, 1.0, 0.026, 1.086, 1.023, 2.2, 20.0, 0.0 },
    // 10 Pentode EF86
    { "Medium drive, even and odd.",                       1, TubeKnee::hard, 0.469, 3.202, 5.124, 1.0, 0.139, 0.686, 0.701, 0.0, 20.0, 0.0 },
    // 11 Power EL34
    { "Heavy drive, odd-led, brighter. Two stages.",       2, TubeKnee::hard, 1.072, 6.901, 11.041, 1.2, 0.032, 0.791, 0.829, 2.5, 30.0, 0.0 },
    // 12 Power EL84
    { "Medium drive, odd-led, brighter, sags.",            1, TubeKnee::round, 0.777, 5.281, 8.450, 1.2, 0.007, 0.735, 0.574, 2.8, 20.0, 0.45 },
    // 13 Power 6L6
    { "Medium drive, odd-led.",                            1, TubeKnee::soft, 0.448, 2.783, 4.453, 1.0, 0.019, 0.668, 0.461, 0.0, 20.0, 0.0 },
    // 14 Power 6V6
    { "Medium drive, even and odd, darker, sags.",         1, TubeKnee::soft, 0.449, 3.945, 6.311, 1.0, 0.177, 0.650, 0.450, -2.0, 20.0, 0.55 },
    // 15 Power KT88
    { "Light drive, odd-led.",                             1, TubeKnee::round, 0.220, 2.752, 4.403, 1.0, 0.062, 1.151, 0.715, 0.0, 20.0, 0.0 },
    // 16 Single 300B
    { "Medium drive, even-led, darker.",                   1, TubeKnee::soft, 0.354, 1.722, 2.756, 1.0, 0.600, 1.112, 0.552, -1.8, 20.0, 0.0 },
    // 17 Single 2A3
    { "Light drive, even-led.",                            1, TubeKnee::soft, 0.250, 0.866, 1.905, 1.0, 0.450, 1.200, 0.750, 0.0, 20.0, 0.0 },
    // 18 Push-Pull
    { "Medium drive, odd-led.",                            1, TubeKnee::round, 1.045, 4.908, 7.854, 1.0, 0.000, 0.868, 0.868, 0.0, 20.0, 0.0 },
    // 19 Starved Plate
    { "Heavy drive, even-led, darker, sags.",              1, TubeKnee::round, 0.191, 4.321, 6.914, 1.0, 0.600, 0.650, 0.450, -2.5, 20.0, 0.60 },
    // 20 Triple Stage
    { "Heavy drive, even and odd. Three stages.",          3, TubeKnee::soft, 0.177, 4.591, 7.345, 1.8, 0.541, 0.838, 0.695, 0.0, 30.0, 0.0 },
} };

// One stage for a stereo pair. process() changes the pair in place and is only called
// while the layer's tube is on. The caller handles switching on and off.
class TubeCore
{
public:
    static constexpr double colourDb = 6.0, colourUndo = 0.15, splitHz = 700.0, toneSplitHz = 2000.0;
    static constexpr double warmthShelfHz = 250.0, warmthShelfGain = 0.8, warmthBias = 0.12;
    static constexpr double warmthOpenHz = 18000.0, warmthShutHz = 2500.0;
    static constexpr double referencePeak = 0.25, referenceHz = 220.0;
    static constexpr double outputBound = 8.0;

    void prepare (double newRate) noexcept
    {
        rate = newRate;
        splitCoef = onePole (splitHz);
        toneCoef = onePole (toneSplitHz);
        shelfCoef = onePole (warmthShelfHz);
        blockerCoef = std::exp (-2.0 * pi * 10.0 / rate);
        sagAttack = 1.0 - std::exp (-1.0 / (0.020 * rate));
        sagCharge = 1.0 - std::exp (-1.0 / (0.004 * rate));
        sagRelease = 1.0 - std::exp (-1.0 / (0.080 * rate));
        reset();
    }

    void reset() noexcept
    {
        for (auto& c : channel) c = {};
        envelope = 0.0;
    }

    // Selects voicing 0..19. Call reset() after changing it, then set().
    void setVoicing (int index) noexcept
    {
        setRow (tubeVoicings[static_cast<std::size_t> (index < 0 ? 0 : (index >= numTubeVoicings ? numTubeVoicings - 1 : index))]);
    }

    // For tuning tools. The row must outlive the core.
    void setRow (const TubeVoicing& row) noexcept
    {
        voicing = &row;
        couplingCoef = std::exp (-2.0 * pi * voicing->couplingHz / rate);
        toneAmount = std::pow (10.0, voicing->toneDb / 20.0) - 1.0;
    }

    // saturation 0..2, warmth 0..1, colour -1..+1. Works out the coefficients; no state changes.
    void set (double saturation, double warmth, double colour) noexcept
    {
        const TubeVoicing& v = *voicing;
        const double s = clampd (saturation, 0.0, 2.0), w = clampd (warmth, 0.0, 1.0), c = clampd (colour, -1.0, 1.0);
        drive = s <= 1.0 ? v.lowGain * std::exp (s * std::log (v.midGain / v.lowGain))
                         : v.midGain * std::exp ((s - 1.0) * std::log (v.highGain / v.midGain));
        bias = v.bias + warmthBias * w;
        perUpper = 1.0 / v.upper;
        perLower = 1.0 / v.lower;
        rest = bias >= 0.0 ? v.upper * knee (bias * perUpper) : v.lower * knee (bias * perLower);
        const double side = std::pow (10.0, c * colourDb / 20.0);
        preLow = 1.0 / side;
        preHigh = side;
        const double back = std::pow (10.0, c * colourDb * colourUndo / 20.0);
        postLow = back;
        postHigh = 1.0 / back;
        shelf = warmthShelfGain * w;
        // The shelf is matched so that it leaves 220 Hz at its level.
        {
            const double a = shelfCoef, angle = 2.0 * pi * referenceHz / rate;
            const double re = 1.0 - (1.0 - a) * std::cos (angle), im = (1.0 - a) * std::sin (angle);
            const double hr = a * re / (re * re + im * im), hi = -a * im / (re * re + im * im);
            shelfMatch = 1.0 / std::sqrt ((1.0 + shelf * hr) * (1.0 + shelf * hr) + shelf * hi * shelf * hi);
        }
        roll = w;
        rollCoef = onePole (warmthOpenHz * std::exp (w * std::log (warmthShutHz / warmthOpenHz)));
    }

    // gain is the level-matching gain for these settings. `charging` is for the unheard
    // warm-up: sag reaches its resting value quickly.
    void process (double& l, double& r, double gain, bool charging = false) noexcept
    {
        const TubeVoicing& v = *voicing;
        double* io[2] = { &l, &r };

        double pre[2];
        for (int side = 0; side < 2; ++side)
        {
            auto& c = channel[static_cast<std::size_t> (side)];
            const double x = *io[side];
            c.split = flushTiny (c.split + splitCoef * (x - c.split));
            pre[side] = preLow * c.split + preHigh * (x - c.split);
        }

        double stageDrive = drive;
        if (v.sag > 0.0)
        {
            const double peak = std::max (std::abs (pre[0]), std::abs (pre[1]));
            envelope = flushTiny (envelope + (peak > envelope ? (charging ? sagCharge : sagAttack) : sagRelease) * (peak - envelope));
            stageDrive /= 1.0 + v.sag * 6.0 * std::min (envelope, 2.0);
        }

        for (int side = 0; side < 2; ++side)
        {
            auto& c = channel[static_cast<std::size_t> (side)];
            double y = shaped (pre[side] * stageDrive);
            for (int i = 1; i < v.stages; ++i)
            {
                // coupling: remove the offset, invert, drive the next stage
                auto& link = c.link[static_cast<std::size_t> (i - 1)];
                const double passed = flushTiny (couplingCoef * (link.out + y - link.in));
                link.in = y;
                link.out = passed;
                y = shaped (-passed * v.nextGain);
            }
            if ((v.stages & 1) == 0)
                y = -y;                                      // always the same way up as the input

            c.tone = flushTiny (c.tone + toneCoef * (y - c.tone));
            y += toneAmount * (y - c.tone);

            const double blocked = flushTiny (y - c.blockIn + blockerCoef * c.blockOut);
            c.blockIn = y;
            c.blockOut = blocked;
            y = blocked;

            c.shelf = flushTiny (c.shelf + shelfCoef * (y - c.shelf));
            y = (y + shelf * c.shelf) * shelfMatch;
            c.roll = flushTiny (c.roll + rollCoef * (y - c.roll));
            y += roll * (c.roll - y);

            c.undo = flushTiny (c.undo + splitCoef * (y - c.undo));
            const double out = gain * (postLow * c.undo + postHigh * (y - c.undo));
            // A soft bound far above normal levels: it only acts when the input is extreme.
            const double q = out * out * perBound2;
            *io[side] = q < 0.01 ? out : out / std::sqrt (std::sqrt (1.0 + q * q));
        }
    }

private:
    struct Link { double in = 0.0, out = 0.0; };
    struct Channel
    {
        double split = 0.0, tone = 0.0, blockIn = 0.0, blockOut = 0.0, shelf = 0.0, roll = 0.0, undo = 0.0;
        std::array<Link, 2> link {};
    };

    double onePole (double hz) const noexcept { return 1.0 - std::exp (-2.0 * pi * std::min (hz, 0.45 * rate) / rate); }

    // Slope 1 at zero, never beyond ±1.
    double knee (double u) const noexcept
    {
        switch (voicing->knee)
        {
            case TubeKnee::soft:  break;
            case TubeKnee::round: return fast::tanh (u);
            case TubeKnee::hard:  { const double q = u * u; return u / std::sqrt (std::sqrt (1.0 + q * q)); }
        }
        return u / std::sqrt (1.0 + u * u);
    }

    // One stage: the resting point, then each half with its own ceiling. Zero in gives
    // exactly zero out.
    double shaped (double u) const noexcept
    {
        const double at = u + bias;
        return at >= 0.0 ? voicing->upper * knee (at * perUpper) - rest : voicing->lower * knee (at * perLower) - rest;
    }

    static constexpr double perBound2 = 1.0 / (outputBound * outputBound);
    const TubeVoicing* voicing = &tubeVoicings[0];
    std::array<Channel, 2> channel {};
    double rest = 0.0, perUpper = 1.0, perLower = 1.0, rate = 96000.0, envelope = 0.0;
    double splitCoef = 0.0, toneCoef = 0.0, shelfCoef = 0.0, blockerCoef = 0.999, couplingCoef = 0.999;
    double sagAttack = 0.0, sagCharge = 0.0, sagRelease = 0.0, toneAmount = 0.0;
    double drive = 1.0, bias = 0.0, preLow = 1.0, preHigh = 1.0, postLow = 1.0, postHigh = 1.0;
    double shelf = 0.0, shelfMatch = 1.0, roll = 0.0, rollCoef = 1.0;
};

// Level matching, measured from the stage itself: the gain that keeps a 220 Hz sine of
// one voice (0.25 peak) at its level, by voicing, Saturation, Warmth and Colour.
// Built once, on first use. Call get() from a normal thread before audio starts.
class TubeLevels
{
public:
    static constexpr int saturationPoints = 17, colourPoints = 5, warmthPoints = 2;

    static const TubeLevels& get()
    {
        static const TubeLevels levels;
        return levels;
    }

    double gain (int voicing, double saturation, double warmth, double colour) const noexcept
    {
        const int v = voicing < 0 ? 0 : (voicing >= numTubeVoicings ? numTubeVoicings - 1 : voicing);
        const double s = clampd (saturation, 0.0, 2.0) * 0.5 * (saturationPoints - 1);
        const double c = (clampd (colour, -1.0, 1.0) + 1.0) * 0.5 * (colourPoints - 1);
        const double w = clampd (warmth, 0.0, 1.0);
        const int si = std::min (static_cast<int> (s), saturationPoints - 2);
        const int ci = std::min (static_cast<int> (c), colourPoints - 2);
        const auto across = [&] (int warm) noexcept
        {
            const auto& t = table[static_cast<std::size_t> (v)][static_cast<std::size_t> (warm)];
            const auto at = [&t] (int a, int b) noexcept { return static_cast<double> (t[static_cast<std::size_t> (a)][static_cast<std::size_t> (b)]); };
            return lerp (lerp (at (si, ci), at (si, ci + 1), c - ci), lerp (at (si + 1, ci), at (si + 1, ci + 1), c - ci), s - si);
        };
        return lerp (across (0), across (1), w);
    }

private:
    TubeLevels() noexcept
    {
        constexpr double measureRate = 24000.0;
        constexpr int length = 2100;                                   // 87.5 ms
        constexpr int tail = 655;                                      // 6 cycles of 220 Hz
        std::array<double, length> input {};
        for (int i = 0; i < length; ++i)
            input[static_cast<std::size_t> (i)] = TubeCore::referencePeak
                                                  * std::sin (2.0 * pi * TubeCore::referenceHz * i / measureRate);
        TubeCore core;
        core.prepare (measureRate);
        for (int v = 0; v < numTubeVoicings; ++v)
            for (int w = 0; w < warmthPoints; ++w)
                for (int s = 0; s < saturationPoints; ++s)
                    for (int c = 0; c < colourPoints; ++c)
                    {
                        core.setVoicing (v);
                        core.reset();
                        core.set (2.0 * s / (saturationPoints - 1), w, 2.0 * c / (colourPoints - 1) - 1.0);
                        double mean = 0.0, square = 0.0;
                        for (int i = 0; i < length; ++i)
                        {
                            double l = input[static_cast<std::size_t> (i)], r = l;
                            core.process (l, r, 1.0, i < length / 2);
                            if (i >= length - tail) { mean += l; square += l * l; }
                        }
                        mean /= tail;
                        const double rms = std::sqrt (std::max (1.0e-18, square / tail - mean * mean));
                        table[static_cast<std::size_t> (v)][static_cast<std::size_t> (w)][static_cast<std::size_t> (s)][static_cast<std::size_t> (c)]
                            = static_cast<float> (TubeCore::referencePeak * std::sqrt (0.5) / rms);
                    }
    }

    std::array<std::array<std::array<std::array<float, colourPoints>, saturationPoints>, warmthPoints>, numTubeVoicings> table {};
};
} // namespace synth
