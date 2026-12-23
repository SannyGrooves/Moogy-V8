#pragma once
// F01 oscillator: triangle (with shape), saw and pulse, anti-aliased with 2-point
// PolyBLEP (steps) and PolyBLAMP (slope corners). Hard sync is corrected the same way.
//
// To correct the sample *before* an edge, the output is delayed by one processing sample.
// That delay is included in the engine's reported latency.
#include <cstddef>
#include "synth/Math.h"
#include "synth/WaveTable.h"

namespace synth
{
enum class Waveform : int { triangle = 0, saw = 1, pulse = 2 };
constexpr int numWaveforms = 3;

// A master-oscillator wrap inside the current sample, used for hard sync.
struct SyncPoint
{
    bool   happened = false;
    double time = 0.0;        // 0 = previous sample, 1 = current sample
};

class Oscillator
{
public:
    static constexpr double maxIncrement = 0.45;        // cycles per processing sample

    void reset (double startPhase) noexcept
    {
        phase = startPhase - std::floor (startPhase);
        pulseHigh = true;
        pulseNeedsInit = true;
        held = 0.0;
        pending = 0.0;
        primed = false;
        fade = 1.0;
        fadeStep = 0.0;
        table = previousTable = nullptr;
    }

    // F11: read a wavetable instead of the analog wave (nullptr: analog). A change while
    // sounding crossfades. Set the frame and mipmap level with setTableRead each sample.
    void setTable (const WaveTable* next, int fadeSamples) noexcept
    {
        if (next == table)
            return;
        if (fadeSamples > 0 && primed)
        {
            previousTable = table;
            previousWave = wave;
            fade = 0.0;
            fadeStep = 1.0 / fadeSamples;
        }
        table = next;
        pulseNeedsInit = true;
    }
    // position 0..1 through the frames; increment as given to process().
    void setTableRead (double position, double increment) noexcept
    {
        tablePosition = position;
        if (increment != levelIncrement)
        {
            levelIncrement = increment;
            WaveTable::chooseLevels (increment, level, levelFade);
        }
    }

    // Switching waveforms crossfades over `fadeSamples` to avoid a click.
    void setWaveform (Waveform w, int fadeSamples) noexcept
    {
        if (w == wave)
            return;
        if (fadeSamples > 0 && primed)
        {
            previousWave = wave;
            previousTable = table;
            fade = 0.0;
            fadeStep = 1.0 / fadeSamples;
        }
        wave = w;
        pulseNeedsInit = true;
    }
    Waveform waveform() const noexcept { return wave; }

    // increment: cycles per sample. shape: 0..1 (triangle). width: 0.05..0.95 (pulse).
    // sync: reset from the master, or nullptr. Returns the previous sample, corrected.
    double process (double increment, double shape, double width, const SyncPoint* sync, SyncPoint* ownWrap) noexcept
    {
        // Negative only with audio-rate FM deep enough to run the wave backwards.
        const double dt = clampd (increment, -maxIncrement, maxIncrement);
        // The falling part of the triangle never gets shorter than 2 samples.
        const double peak = clampd (0.5 + 0.5 * shape, 0.5, std::max (0.5, 1.0 - 2.0 * std::abs (dt)));

        if (pulseNeedsInit)
        {
            pulseHigh = phase < width;
            pulseNeedsInit = false;
        }
        if (ownWrap != nullptr)
            *ownWrap = {};

        double before = 0.0;   // correction for the previous (held) sample
        double after = 0.0;    // correction for the current sample

        if (sync != nullptr && sync->happened)
        {
            const double t = clampd (sync->time, 0.0, 1.0);
            advance (0.0, t, dt, peak, width, before, after, ownWrap);

            // Jump to phase 0 at time t.
            const double valueBefore = valueAt (wave, table, phase, peak, pulseHigh);
            const double slopeBefore = slope (phase, peak, dt);
            phase = 0.0;
            pulseHigh = true;
            const double valueAfter = valueAt (wave, table, 0.0, peak, true);
            addStep (t, valueAfter - valueBefore, before, after);
            if (table == nullptr)
                addCorner (t, slope (0.0, peak, dt) - slopeBefore, before, after);

            advance (t, 1.0, dt, peak, width, before, after, ownWrap);
        }
        else
        {
            advance (0.0, 1.0, dt, peak, width, before, after, ownWrap);
        }

        double now = valueAt (wave, table, phase, peak, pulseHigh);
        if (fade < 1.0)
        {
            now = lerp (valueAt (previousWave, previousTable, phase, peak, phase < width), now, fade);
            fade = std::min (1.0, fade + fadeStep);
        }

        const double out = primed ? held + pending + before : 0.0;
        held = now;
        pending = after;
        primed = true;
        return out;
    }

    double currentPhase() const noexcept { return phase; }

private:
    double valueAt (Waveform w, const WaveTable* t, double p, double peak, bool high) const noexcept
    {
        if (t == nullptr)
            return naive (w, p, peak, high);
        return t->read (p, tablePosition * (t->frames() - 1), level, levelFade);
    }

    static double naive (Waveform w, double p, double peak, bool high) noexcept
    {
        switch (w)
        {
            case Waveform::saw:   return 2.0 * p - 1.0;
            case Waveform::pulse: return high ? 1.0 : -1.0;
            case Waveform::triangle:
            default:
                return p < peak ? -1.0 + 2.0 * p / peak : 1.0 - 2.0 * (p - peak) / (1.0 - peak);
        }
    }

    // Slope per sample, only meaningful for the triangle.
    double slope (double p, double peak, double dt) const noexcept
    {
        if (wave != Waveform::triangle)
            return 0.0;
        return p < peak ? 2.0 * dt / peak : -2.0 * dt / (1.0 - peak);
    }

    // PolyBLEP: a step of height h at time t between the previous (0) and current (1) sample.
    static void addStep (double t, double h, double& before, double& after) noexcept
    {
        before += h * 0.5 * (1.0 - t) * (1.0 - t);
        after  -= h * 0.5 * t * t;
    }
    // PolyBLAMP: the slope changes by `change` (per sample) at time t.
    static void addCorner (double t, double change, double& before, double& after) noexcept
    {
        const double u = 1.0 - t;
        before += change * u * u * u / 6.0;
        after  += change * t * t * t / 6.0;
    }

    // Moves the phase from time t0 to t1, correcting every edge crossed on the way.
    void advance (double t0, double t1, double dt, double peak, double width,
                  double& before, double& after, SyncPoint* ownWrap) noexcept
    {
        const double distance = dt * (t1 - t0);
        double next = phase + distance;
        if (dt == 0.0)
        {
            phase = next;
            return;
        }
        if (table != nullptr)                      // already band-limited: only wrap
        {
            if (next >= 1.0)
            {
                if (ownWrap != nullptr)
                    *ownWrap = { true, clampd (t0 + (1.0 - phase) / dt, t0, t1) };
                next -= 1.0;
            }
            else if (next < 0.0)
                next += 1.0;
            phase = next;
            return;
        }
        if (dt < 0.0)
        {
            retreat (t0, t1, dt, next, peak, width, before, after);
            return;
        }
        const auto timeAt = [=, start = phase] (double position) noexcept
        {
            return clampd (t0 + (position - start) / dt, t0, t1);
        };
        // Two divisions, so it is worked out only when a triangle corner is crossed.
        const auto corner = [dt, peak] () noexcept { return 2.0 * dt / peak + 2.0 * dt / (1.0 - peak); };

        if (wave == Waveform::pulse && pulseHigh && next >= width)
        {
            addStep (timeAt (width), -2.0, before, after);
            pulseHigh = false;
        }
        if (wave == Waveform::triangle && phase < peak && next >= peak)
            addCorner (timeAt (peak), -corner(), before, after);

        if (next >= 1.0)
        {
            const double wrapTime = timeAt (1.0);
            if (wave == Waveform::saw)
                addStep (wrapTime, -2.0, before, after);
            else if (wave == Waveform::pulse && ! pulseHigh)
                addStep (wrapTime, 2.0, before, after);
            else if (wave == Waveform::triangle)
                addCorner (wrapTime, corner(), before, after);
            if (ownWrap != nullptr)
                *ownWrap = { true, wrapTime };

            next -= 1.0;
            pulseHigh = true;
            // A very high note can also pass the next edge in the same sample.
            if (wave == Waveform::pulse && next >= width)
            {
                addStep (timeAt (1.0 + width), -2.0, before, after);
                pulseHigh = false;
            }
            if (wave == Waveform::triangle && next >= peak)
                addCorner (timeAt (1.0 + peak), -corner(), before, after);
        }
        phase = next;
    }

    // Through-zero FM: the phase moving backwards, with the same edge corrections.
    // A backwards wrap does not sync the other oscillators.
    void retreat (double t0, double t1, double dt, double next, double peak, double width,
                  double& before, double& after) noexcept
    {
        const auto timeAt = [=, start = phase] (double position) noexcept
        {
            return clampd (t0 + (position - start) / dt, t0, t1);
        };
        const double speed = -dt;
        const double corner = 2.0 * speed / peak + 2.0 * speed / (1.0 - peak);

        if (wave == Waveform::pulse && ! pulseHigh && phase >= width && next < width)
        {
            addStep (timeAt (width), 2.0, before, after);
            pulseHigh = true;
        }
        if (wave == Waveform::triangle && phase >= peak && next < peak)
            addCorner (timeAt (peak), -corner, before, after);
        if (next < 0.0)
        {
            const double wrapTime = timeAt (0.0);
            if (wave == Waveform::saw)
                addStep (wrapTime, 2.0, before, after);
            else if (wave == Waveform::pulse && pulseHigh)
                addStep (wrapTime, -2.0, before, after);
            else if (wave == Waveform::triangle)
                addCorner (wrapTime, corner, before, after);
            next += 1.0;
            pulseHigh = false;
            if (wave == Waveform::pulse && next < width)
            {
                addStep (timeAt (width - 1.0), 2.0, before, after);
                pulseHigh = true;
            }
            if (wave == Waveform::triangle && next < peak)
                addCorner (timeAt (peak - 1.0), -corner, before, after);
        }
        phase = next;
    }

    const WaveTable* table = nullptr;
    const WaveTable* previousTable = nullptr;
    double tablePosition = 0.0, levelIncrement = -1.0e9, levelFade = 0.0;
    int level = 0;
    Waveform wave = Waveform::saw, previousWave = Waveform::saw;
    double phase = 0.0, held = 0.0, pending = 0.0, fade = 1.0, fadeStep = 0.0;
    bool pulseHigh = true, pulseNeedsInit = true, primed = false;
};

// D034: white noise at a fixed peak spreads over the whole processing band, so a higher
// rate would leave less of it below 20 kHz. This gain keeps that level the same at every
// rate. It is exactly 1 at 96 kHz (48 kHz, 2x); the noise peak is then no longer 1 elsewhere.
constexpr double noiseReferenceRate = 96000.0;
inline double noiseGainFor (double processingRate) noexcept { return std::sqrt (processingRate / noiseReferenceRate); }

// F02 noise source: seeded white noise, one sample of delay to match the oscillators.
class NoiseSource
{
public:
    void reset (std::uint64_t seed) noexcept
    {
        random.seed (seed);
        held = 0.0;
    }
    double process() noexcept
    {
        const double out = held;
        held = random.bipolar();
        return out;
    }

private:
    Random random;
    double held = 0.0;
};
} // namespace synth
