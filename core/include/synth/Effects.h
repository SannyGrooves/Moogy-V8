#pragma once
// F14 layer effects and F15 saturation. The order is fixed (D112):
//   voice rate (2x or 4x, before the downsampler): tube, saturation, low-pass, ring modulator
//   host rate: phaser, delay, delay 2, chorus or flanger (1.3: delay 2 replaced the pattern
//   filter and the tracking oscillator, D069)
// An effect that is off is skipped entirely, so the audio passes bit for bit. Switching
// one on or off crossfades over 5 ms; switching off discards its tail. All memory is
// reserved in prepare(). Every constant here is a guess, not judged by ear.
// HOW TO CHANGE an effect: edit its class. To add one: add it to LayerEffects.
#include "synth/Filters.h"
#include "synth/Lfo.h"
#include "synth/Patch.h"
#include "synth/Tube.h"

#include <array>
#include <cstddef>
#include <cstring>
#include <vector>

namespace synth
{
// The on/off crossfade shared by every effect. step() returns false when the effect is
// fully off and must be skipped.
class EffectSwitch
{
public:
    void snap (bool on) noexcept            { amount.snap (on ? 1.0 : 0.0); }
    void set (bool on, int samples) noexcept { amount.setTarget (on ? 1.0 : 0.0, samples); }
    bool running() const noexcept           { return amount.value() > 0.0 || amount.targetValue() > 0.0; }
    double tick() noexcept                  { return amount.tick(); }
    double value() const noexcept           { return amount.value(); }
    double target() const noexcept          { return amount.targetValue(); }

private:
    Ramp amount;
};

// A control that moves to its target in a straight line.
class Smoothed
{
public:
    void set (double v, int samples) noexcept
    {
        if (samples <= 0) ramp.snap (v);
        else ramp.setTarget (v, samples);
    }
    double tick() noexcept        { return ramp.tick(); }
    double value() const noexcept { return ramp.value(); }
    bool moving() const noexcept  { return ramp.isMoving(); }

private:
    Ramp ramp;
};

// A delay line read at a fractional distance (4-point Hermite).
class DelayLine
{
public:
    void prepare (int longest)
    {
        std::size_t size = 16;
        while (size < static_cast<std::size_t> (longest) + 8)
            size <<= 1;
        data.assign (size, 0.0f);
        mask = size - 1;
        at = 0;
    }
    void clear() noexcept
    {
        if (! data.empty())
            std::memset (data.data(), 0, data.size() * sizeof (float));
        at = 0;
    }
    // The sample written `delay` samples ago, before this sample is written. delay >= 2.
    double read (double delay) const noexcept
    {
        const int whole = static_cast<int> (delay);
        const double f = delay - whole;
        const auto tap = [this] (int back) noexcept
        { return static_cast<double> (data[(at - static_cast<std::size_t> (back)) & mask]); };
        const double xm = tap (whole - 1), x0 = tap (whole), x1 = tap (whole + 1), x2 = tap (whole + 2);
        const double c1 = 0.5 * (x1 - xm);
        const double c2 = xm - 2.5 * x0 + 2.0 * x1 - 0.5 * x2;
        const double c3 = 0.5 * (x2 - xm) + 1.5 * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }
    void write (double v) noexcept
    {
        data[at & mask] = static_cast<float> (flushTiny (v));
        at = (at + 1) & mask;
    }

private:
    std::vector<float> data;
    std::size_t mask = 0, at = 0;
};

// ---------------------------------------------------------------- F15 saturation

// Two original curves, named for the kind of colour they aim at. They model no particular
// circuit or product. A table keeps a 0.25-peak sine (one voice) at about the same RMS.
class Saturator
{
public:
    static constexpr int compensationPoints = 33;
    static constexpr double referencePeak = 0.25, maximumValveGain = 11.0, maximumTransformerGain = 9.0;

    void prepare (double rate)
    {
        blockerCoef = std::exp (-2.0 * pi * 10.0 / rate);        // removes the valve curve's offset
        lowCoef = 1.0 - std::exp (-2.0 * pi * 200.0 / rate);     // transformer: lows driven harder
        for (int type = 0; type < 2; ++type)
            for (int p = 0; p < compensationPoints; ++p)
            {
                const double drive = static_cast<double> (p) / (compensationPoints - 1);
                constexpr int n = 256;
                double mean = 0.0, square = 0.0;
                for (int i = 0; i < n; ++i)
                {
                    const double y = curve (type + 1, referencePeak * std::sin (2.0 * pi * i / n), drive);
                    mean += y;
                    square += y * y;
                }
                mean /= n;
                const double rms = std::sqrt (std::max (1.0e-18, square / n - mean * mean));
                table[static_cast<std::size_t> (type)][static_cast<std::size_t> (p)] = referencePeak * std::sqrt (0.5) / rms;
            }
        reset();
    }
    void reset() noexcept { for (auto& c : channel) c = {}; }

    static double curve (int type, double x, double drive) noexcept
    {
        if (type == 1)                                           // valve style: uneven halves
        {
            const double gain = 1.0 + (maximumValveGain - 1.0) * drive;
            constexpr double bias = 0.35;
            return fast::tanh (gain * x + bias) - 0.33637554433633;   // tanh(bias)
        }
        const double v = (1.0 + (maximumTransformerGain - 1.0) * drive) * x;
        return v / std::sqrt (1.0 + v * v);                      // transformer style: even halves
    }

    double process (int type, int side, double x, double drive) noexcept
    {
        auto& c = channel[static_cast<std::size_t> (side)];
        const double at = clampd (drive, 0.0, 1.0) * (compensationPoints - 1);
        const int i = std::min (static_cast<int> (at), compensationPoints - 2);
        const auto& row = table[static_cast<std::size_t> (type - 1)];
        const double gain = lerp (row[static_cast<std::size_t> (i)], row[static_cast<std::size_t> (i + 1)], at - i);
        if (type == 1)
        {
            const double y = curve (1, x, drive) * gain;
            c.blocked = flushTiny (y - c.last + blockerCoef * c.blocked);
            c.last = y;
            return c.blocked;
        }
        c.lowIn = flushTiny (c.lowIn + lowCoef * (x - c.lowIn));
        const double y = curve (2, x + 0.6 * c.lowIn, drive) * gain;
        c.lowOut = flushTiny (c.lowOut + lowCoef * (y - c.lowOut));
        return y - 0.375 * c.lowOut;
    }

private:
    struct Channel { double last = 0.0, blocked = 0.0, lowIn = 0.0, lowOut = 0.0; };
    std::array<Channel, 2> channel {};
    std::array<std::array<double, compensationPoints>, 2> table {};
    double blockerCoef = 0.999, lowCoef = 0.01;
};

// ---------------------------------------------------------------- tube stage

// The tube stage with its switching and smoothing (docs/TUBE_AND_FINAL_PLAN.md). Changing
// the voicing fades the old one out, warms the new one up for 20 ms, then fades it in.
class TubeStage
{
public:
    void prepare (double rate)
    {
        levels = &TubeLevels::get();                               // built here, not on the audio thread
        warmUp = static_cast<int> (std::lround (warmUpSeconds * rate));
        core.prepare (rate);
        reset();
    }

    // A newly chosen voicing first listens, unheard, for this long, so that its filters
    // and resting point have settled before it fades in.
    static constexpr double warmUpSeconds = 0.020;

    void reset() noexcept
    {
        core.reset();
        warming = 0;
        setCurrent (current);
    }

    // type: 0 off, or 1 to numTubeVoicings. samples: the length of every change.
    void apply (int type, double newSaturation, double newWarmth, double newColour, bool immediately, int samples) noexcept
    {
        wanted = type < 0 ? 0 : (type > numTubeVoicings ? numTubeVoicings : type);
        ramp = samples;
        const int n = immediately || ! onSwitch.running() ? 0 : samples;
        saturation.set (newSaturation, n);
        warmth.set (newWarmth, n);
        colour.set (newColour, n);
        if (immediately)
        {
            if (wanted != 0 && (wanted != current || ! onSwitch.running()))
            {
                setCurrent (wanted);
                core.reset();
            }
            onSwitch.snap (wanted != 0);
            warming = 0;
        }
        else if (onSwitch.running())
            onSwitch.set (wanted != 0 && wanted == current, samples);   // another voicing fades out first
    }

    bool isActive() const noexcept      { return onSwitch.running() || wanted != 0; }
    bool isRunning() const noexcept     { return onSwitch.running(); }

    void process (double& l, double& r) noexcept
    {
        if (onSwitch.running())
        {
            const double on = onSwitch.tick();
            update (saturation.tick(), warmth.tick(), colour.tick());
            double wetL = l, wetR = r;
            core.process (wetL, wetR, gain);
            l += on * (wetL - l);
            r += on * (wetR - r);
            if (! onSwitch.running())
                core.reset();
        }
        else if (wanted != 0)
        {
            if (warming == 0 || current != wanted)
            {
                setCurrent (wanted);
                core.reset();
                warming = warmUp;
            }
            update (saturation.tick(), warmth.tick(), colour.tick());
            double unheardL = l, unheardR = r;
            core.process (unheardL, unheardR, gain, true);
            if (--warming <= 0)
            {
                warming = 0;
                onSwitch.set (true, ramp);
            }
        }
    }

private:
    void update (double s, double w, double c) noexcept
    {
        if (s != cachedSaturation || w != cachedWarmth || c != cachedColour)
        {
            cachedSaturation = s;
            cachedWarmth = w;
            cachedColour = c;
            core.set (s, w, c);
            gain = levels->gain (current - 1, s, w, c);
        }
    }

    void setCurrent (int type) noexcept
    {
        current = type < 1 ? 1 : type;
        core.setVoicing (current - 1);
        cachedSaturation = -1.0;                                   // work the coefficients out again
    }

    TubeCore core;
    const TubeLevels* levels = nullptr;
    EffectSwitch onSwitch;
    Smoothed saturation, warmth, colour;
    double cachedSaturation = -1.0, cachedWarmth = -1.0, cachedColour = -2.0, gain = 1.0;
    int current = 1, wanted = 0, ramp = 480, warmUp = 1920, warming = 0;
};

// ---------------------------------------------------------------- voice-rate chain

class VoiceRateEffects
{
public:
    void prepare (double newRate)
    {
        rate = newRate;
        ramp = std::max (1, static_cast<int> (std::lround (0.005 * rate)));
        saturator.prepare (rate);
        tube.prepare (rate);
        reset();
    }

    void reset() noexcept
    {
        tube.reset();
        saturator.reset();
        for (auto& f : filter) f.reset();
        ringPhase = 0.0;
        cachedCutoff = -1.0;
    }

    void apply (const EffectSettings& s, bool immediately) noexcept
    {
        const int n = immediately ? 0 : ramp;
        tube.apply (s.tubeType, s.tubeSaturation, s.tubeWarmth, s.tubeColour, immediately, ramp);
        const int wanted = static_cast<int> (s.saturation);
        pendingType = wanted;
        if (immediately || ! saturationSwitch.running())
            type = wanted != 0 ? wanted : type;
        if (immediately) saturationSwitch.snap (wanted != 0);
        else saturationSwitch.set (wanted != 0 && wanted == type, n);     // another type fades out first
        drive.set (s.saturationDrive, n);
        saturationMix.set (s.saturationMix, n);

        if (immediately) { lowPassSwitch.snap (s.lowPassOn); ringSwitch.snap (s.ringOn); }
        else { lowPassSwitch.set (s.lowPassOn, n); ringSwitch.set (s.ringOn, n); }
        cutoff.set (std::log2 (static_cast<double> (s.lowPassCutoffHz)), n);
        resonance.set (s.lowPassResonance, n);
        ringHz.set (std::log2 (static_cast<double> (s.ringHz)), n);
        ringMix.set (s.ringMix, n);
    }

    bool isActive() const noexcept
    {
        return tube.isActive() || saturationSwitch.running() || pendingType != 0 || lowPassSwitch.running()
               || ringSwitch.running();
    }

    // One voice-rate sample of both channels, in place.
    void process (float& left, float& right) noexcept
    {
        double l = left, r = right;
        if (tube.isActive())
            tube.process (l, r);
        if (saturationSwitch.running())
        {
            const double on = saturationSwitch.tick();
            const double d = drive.tick(), m = saturationMix.tick() * on;
            l += m * (saturator.process (type, 0, l, d) - l);
            r += m * (saturator.process (type, 1, r, d) - r);
            if (! saturationSwitch.running())
                saturator.reset();
        }
        else if (pendingType != 0)
        {
            type = pendingType;                                    // the old type has faded out
            saturator.reset();
            saturationSwitch.set (true, ramp);
        }
        if (lowPassSwitch.running())
        {
            const double on = lowPassSwitch.tick();
            const double octaves = cutoff.tick(), res = resonance.tick();
            if (octaves != cachedCutoff || res != cachedResonance)
            {
                cachedCutoff = octaves;
                cachedResonance = res;
                const double g = filterG (limitCutoff (std::exp2 (octaves), rate), rate);
                const double k = StateVariableFilter::dampingFor (res * 0.8);
                for (auto& f : filter) f.set (g, k);
            }
            l += on * (filter[0].process (l).low - l);
            r += on * (filter[1].process (r).low - r);
            if (! lowPassSwitch.running())
                for (auto& f : filter) f.reset();
        }
        if (ringSwitch.running())
        {
            const double on = ringSwitch.tick();
            const double octaves = ringHz.tick(), m = ringMix.tick() * on;
            if (octaves != cachedRing)
            {
                cachedRing = octaves;
                ringStep = std::exp2 (octaves) / rate;
            }
            const double carrier = fast::sin2pi (ringPhase);
            ringPhase += ringStep;
            if (ringPhase >= 1.0) ringPhase -= 1.0;
            l += m * (l * carrier - l);
            r += m * (r * carrier - r);
            if (! ringSwitch.running())
                ringPhase = 0.0;
        }
        left = static_cast<float> (l);
        right = static_cast<float> (r);
    }

private:
    TubeStage tube;
    Saturator saturator;
    std::array<StateVariableFilter, 2> filter {};
    EffectSwitch saturationSwitch, lowPassSwitch, ringSwitch;
    Smoothed drive, saturationMix, cutoff, resonance, ringHz, ringMix;
    double rate = 96000.0, ringPhase = 0.0, ringStep = 0.0, cachedRing = -1000.0;
    double cachedCutoff = -1.0, cachedResonance = -1.0;
    int ramp = 480, type = 1, pendingType = 0;
};

// ---------------------------------------------------------------- phaser

class Phaser
{
public:
    static constexpr int stages = 6;
    void reset() noexcept
    {
        for (auto& side : state) side.fill (0.0);
        last = {};
        phase = 0.0;
    }
    // depth 0..1 sweeps up to 4 octaves above 200 Hz; feedback -0.9..0.9
    void process (double& l, double& r, double hzPerSample, double depth, double feedback, double mix, double rate) noexcept
    {
        double* io[2] = { &l, &r };
        for (int side = 0; side < 2; ++side)
        {
            const double lfo = 0.5 + 0.5 * fast::sin2pi (wrap (phase + 0.25 * side));
            const double hz = 200.0 * std::exp2 (4.0 * depth * lfo);
            const double t = fast::tan (pi * std::min (hz, 0.45 * rate) / rate);
            const double a = (t - 1.0) / (t + 1.0);
            const double dry = *io[side];
            double x = dry + feedback * last[static_cast<std::size_t> (side)];
            for (auto& z : state[static_cast<std::size_t> (side)])
            {
                const double y = a * x + z;
                z = flushTiny (x - a * y);
                x = y;
            }
            last[static_cast<std::size_t> (side)] = x;
            *io[side] = dry + mix * (0.5 * (dry + x) - dry);
        }
        phase = wrap (phase + hzPerSample);
    }

private:
    static double wrap (double p) noexcept { return p >= 1.0 ? p - 1.0 : p; }
    std::array<std::array<double, stages>, 2> state {};
    std::array<double, 2> last {};
    double phase = 0.0;
};

// ---------------------------------------------------------------- delay

// A synced time longer than 2 s is halved until it fits; `halvings` says how often.
inline double delaySecondsFor (bool sync, double seconds, int division, double tempo, int& halvings) noexcept
{
    halvings = 0;
    if (! sync)
        return clampd (seconds, 0.001, 2.0);
    const int i = division < 0 ? 0 : (division >= numSyncDivisions ? numSyncDivisions - 1 : division);
    double s = syncQuarters[i] * 60.0 / clampd (tempo, minTempo, maxTempo);
    while (s > 2.0 + 1.0e-9)
    {
        s *= 0.5;
        ++halvings;
    }
    return std::max (0.001, s);
}

// ---------------------------------------------------------------- delay filters

// A low cut and a high cut, 12 dB/octave each (state-variable, Q 0.71), for both channels.
// The cutoffs glide on a log scale. Each filter is skipped while it rests at the end of its
// range (20 Hz low cut, 20 kHz high cut), so then the sound passes untouched.
class CutFilters
{
public:
    void prepare (double newRate) noexcept
    {
        rate = newRate;
        set (minLowCutHz, maxHighCutHz, 0);                 // both off until told otherwise
        reset();
    }
    void reset() noexcept
    {
        for (auto& f : low) f.reset();
        for (auto& f : high) f.reset();
        cachedLow = cachedHigh = -1.0;
    }
    void set (double lowCutHz, double highCutHz, int samples) noexcept
    {
        lowCut.set (std::log2 (clampd (lowCutHz, minLowCutHz, maxLowCutHz)), samples);
        highCut.set (std::log2 (clampd (highCutHz, minHighCutHz, maxHighCutHz)), samples);
    }
    // Once a sample, before run().
    void tick() noexcept
    {
        const double lo = lowCut.tick(), hi = highCut.tick();
        const double lowestOctave = std::log2 (static_cast<double> (minLowCutHz));
        const double highestOctave = std::log2 (static_cast<double> (maxHighCutHz));
        const bool wasLow = lowOn, wasHigh = highOn;
        lowOn = lowCut.moving() || lo > lowestOctave + 1.0e-9;
        highOn = highCut.moving() || hi < highestOctave - 1.0e-9;
        if (lowOn && lo != cachedLow)
        {
            cachedLow = lo;
            const double g = filterG (limitCutoff (std::exp2 (lo), rate), rate);
            for (auto& f : low) f.set (g, butterworth);
        }
        if (highOn && hi != cachedHigh)
        {
            cachedHigh = hi;
            const double g = filterG (limitCutoff (std::exp2 (hi), rate), rate);
            for (auto& f : high) f.set (g, butterworth);
        }
        if (wasLow && ! lowOn) for (auto& f : low) f.reset();
        if (wasHigh && ! highOn) for (auto& f : high) f.reset();
    }
    double run (int side, double x) noexcept
    {
        const auto i = static_cast<std::size_t> (side);
        if (lowOn) x = low[i].process (x).high;
        if (highOn) x = high[i].process (x).low;
        return x;
    }
    bool isFiltering() const noexcept { return lowOn || highOn; }

private:
    static constexpr double butterworth = 1.4142135623730951;     // damping k = 1/Q
    std::array<StateVariableFilter, 2> low {}, high {};
    Smoothed lowCut, highCut;
    double rate = 48000.0, cachedLow = -1.0, cachedHigh = -1.0;
    bool lowOn = false, highOn = false;
};

// ---------------------------------------------------------------- delay 2

// Delay 2's time. A synced time longer than maxDelay2Seconds is halved until it fits.
inline double delay2SecondsFor (bool sync, double seconds, int division, double tempo, int& halvings) noexcept
{
    halvings = 0;
    if (! sync)
        return clampd (seconds, 0.001, maxDelay2Seconds);
    const int i = division < 0 ? 0 : (division >= numDelay2Divisions ? numDelay2Divisions - 1 : division);
    double s = delay2Quarters[i] * 60.0 / clampd (tempo, minTempo, maxTempo);
    while (s > maxDelay2Seconds + 1.0e-9)
    {
        s *= 0.5;
        ++halvings;
    }
    return std::max (0.001, s);
}

// A stereo delay whose time an LFO moves (locked to the beat: one cycle per chosen length
// of the clock), with a low cut and high cut in its feedback path, ping-pong, and ducking:
// the echoes dip while the layer itself is loud and come up in its gaps.
// Original design; every constant is a guess, not judged by ear.
class ModulatedDelay
{
public:
    static constexpr double glideSeconds = 0.2;
    static constexpr double duckAttackSeconds = 0.005, duckReleaseSeconds = 0.25;
    static constexpr double duckFullLevel = 0.25;            // input level that ducks fully (-12 dBFS)

    // Reserves memory: not for the audio thread.
    void prepare (double newRate)
    {
        rate = newRate;
        ramp = std::max (1, static_cast<int> (std::lround (0.005 * rate)));
        const int longest = static_cast<int> (std::ceil ((maxDelay2Seconds + 0.002 * maxDelay2ModMs) * rate)) + 8;
        for (auto& d : line) d.prepare (longest);
        cuts.prepare (rate);
        duckAttack = 1.0 - std::exp (-1.0 / (duckAttackSeconds * rate));
        duckRelease = 1.0 - std::exp (-1.0 / (duckReleaseSeconds * rate));
        reset();
    }
    void reset() noexcept
    {
        for (auto& d : line) d.clear();
        cuts.reset();
        envelope = 0.0;
        used = false;
    }

    void apply (const EffectSettings& s, double tempo, bool immediately) noexcept
    {
        settings = s;
        const int n = immediately ? 0 : ramp;
        const bool starting = s.delay2On && ! onSwitch.running();
        if (immediately) onSwitch.snap (s.delay2On);
        else onSwitch.set (s.delay2On, n);
        feedback.set (s.delay2Feedback, n);
        mix.set (s.delay2Mix, n);
        depth.set (s.delay2ModDepth * maxDelay2ModMs * 0.001 * rate, n);
        duck.set (s.delay2Duck, n);
        pingPong.set (s.delay2PingPong ? 1.0 : 0.0, immediately ? 0 : ramp * 4);
        cuts.set (s.delay2LowCutHz, s.delay2HighCutHz, n);
        setTime (tempo, immediately || starting);
    }
    void setTime (double tempo, bool immediately) noexcept
    {
        lastTempo = tempo;
        const double seconds = delay2SecondsFor (settings.delay2Sync, settings.delay2Seconds, settings.delay2Division, tempo, halvings);
        time.set (std::max (2.0, seconds * rate), immediately ? 0 : static_cast<int> (glideSeconds * rate));
    }

    bool isRunning() const noexcept    { return onSwitch.running(); }
    double samples() const noexcept    { return time.value(); }
    int halvingsInUse() const noexcept { return halvings; }

    // `quarters`: the clock position, so the LFO stays in time with the music.
    void process (double& l, double& r, double quarters, double tempo) noexcept
    {
        if (! onSwitch.running())
        {
            if (used)
                reset();
            return;
        }
        if (tempo != lastTempo && settings.delay2Sync)
            setTime (tempo, false);
        used = true;
        const double on = onSwitch.tick();
        const double base = time.tick(), fb = feedback.tick(), wet = mix.tick() * on, swing = depth.tick();
        const double ducking = duck.tick(), pp = pingPong.tick();
        cuts.tick();

        // The LFO, locked to the clock: one cycle per chosen length. The right side runs a
        // quarter cycle later, so the two sides move apart a little.
        const int m = settings.delay2ModDivision;
        const double length = syncQuarters[m < 0 ? 0 : (m >= numSyncDivisions ? numSyncDivisions - 1 : m)];
        double phase = quarters / length;
        phase -= std::floor (phase);
        double distance[2] = { base, base };
        if (swing > 0.0)
        {
            distance[0] = std::max (2.0, base + swing * fast::sin2pi (phase));
            double p = phase + 0.25;
            if (p >= 1.0) p -= 1.0;
            distance[1] = std::max (2.0, base + swing * fast::sin2pi (p));
        }

        double echo[2];
        for (int side = 0; side < 2; ++side)
            echo[side] = cuts.run (side, line[static_cast<std::size_t> (side)].read (distance[side]));

        // Ping-pong: both inputs go into the left line, and each side feeds the other.
        const double mono = 0.5 * (l + r);
        const double straightL = on * l + fb * echo[0], straightR = on * r + fb * echo[1];
        const double crossL = on * mono + fb * echo[1], crossR = fb * echo[0];
        line[0].write (straightL + pp * (crossL - straightL));
        line[1].write (straightR + pp * (crossR - straightR));

        // Ducking follows the layer's own level, so the echoes fill its gaps.
        const double level = std::max (std::abs (l), std::abs (r));
        envelope = flushTiny (envelope + (level > envelope ? duckAttack : duckRelease) * (level - envelope));
        const double dip = 1.0 - ducking * clampd (envelope / duckFullLevel, 0.0, 1.0);
        l += wet * (dip * echo[0] - l);
        r += wet * (dip * echo[1] - r);
        if (! onSwitch.running())
            reset();
    }

private:
    EffectSettings settings {};
    std::array<DelayLine, 2> line;
    CutFilters cuts;
    EffectSwitch onSwitch;
    Smoothed time, feedback, mix, depth, duck, pingPong;
    double rate = 48000.0, lastTempo = 120.0, envelope = 0.0, duckAttack = 0.1, duckRelease = 0.001;
    int ramp = 240, halvings = 0;
    bool used = false;
};

// ---------------------------------------------------------------- host-rate chain

class HostRateEffects
{
public:
    static constexpr double delayGlideSeconds = 0.2;

    // Reserves memory: not for the audio thread.
    void prepare (double newRate)
    {
        rate = newRate;
        ramp = std::max (1, static_cast<int> (std::lround (0.005 * rate)));
        for (auto& d : delayLine) d.prepare (static_cast<int> (std::ceil (2.0 * rate)) + 4);
        for (auto& d : chorusLine) d.prepare (static_cast<int> (std::ceil (0.05 * rate)) + 4);
        delayCuts.prepare (rate);
        delay2.prepare (rate);
        reset();
    }

    void reset() noexcept
    {
        phaser.reset();
        delay2.reset();
        delayCuts.reset();
        for (auto& d : delayLine) d.clear();
        for (auto& d : chorusLine) d.clear();
        chorusPhase = 0.0;
        delayUsed = chorusUsed = false;
    }

    void apply (const EffectSettings& s, double tempo, bool immediately) noexcept
    {
        settings = s;
        const int n = immediately ? 0 : ramp;
        EffectSwitch* switches[] = { &phaserSwitch, &delaySwitch, &chorusSwitch };
        const bool wanted[] = { s.phaserOn, s.delayOn, s.chorusOn };
        const bool startingDelay = s.delayOn && ! delaySwitch.running();
        for (int i = 0; i < 3; ++i)
        {
            if (immediately) switches[i]->snap (wanted[i]);
            else switches[i]->set (wanted[i], n);
        }
        phaserRate.set (s.phaserRateHz, n);       phaserDepth.set (s.phaserDepth, n);
        phaserFeedback.set (s.phaserFeedback, n); phaserMix.set (s.phaserMix, n);
        delayFeedback.set (s.delayFeedback, n);   delayMix.set (s.delayMix, n);
        delayCuts.set (s.delayLowCutHz, s.delayHighCutHz, n);
        chorusRate.set (s.chorusRateHz, n);       chorusDepth.set (s.chorusDepth, n);
        chorusFeedback.set (s.chorusFeedback, n); chorusMix.set (s.chorusMix, n);
        // A mode change fades through the new delay range; the ramp keeps it free of clicks.
        flange.set (s.flanger ? 1.0 : 0.0, immediately ? 0 : ramp * 4);
        setDelayTime (tempo, immediately || startingDelay);
        delay2.apply (s, tempo, immediately);
    }

    // Called when the tempo changes, so a synced delay follows it.
    void setDelayTime (double tempo, bool immediately) noexcept
    {
        lastTempo = tempo;
        const double seconds = delaySecondsFor (settings.delaySync, settings.delaySeconds, settings.delayDivision,
                                                tempo, delayHalvings);
        delayTime.set (std::max (2.0, seconds * rate), immediately ? 0 : static_cast<int> (delayGlideSeconds * rate));
    }

    bool isActive() const noexcept
    {
        return phaserSwitch.running() || delaySwitch.running() || delay2.isRunning() || chorusSwitch.running();
    }
    double delaySamples() const noexcept   { return delayTime.value(); }
    int halvings() const noexcept          { return delayHalvings; }
    double delay2Samples() const noexcept  { return delay2.samples(); }
    int delay2Halvings() const noexcept    { return delay2.halvingsInUse(); }

    // `quarters` is the clock position, for delay 2's LFO.
    void process (float& left, float& right, double quarters, double tempo) noexcept
    {
        if (tempo != lastTempo && settings.delaySync)
            setDelayTime (tempo, false);
        double l = left, r = right;
        if (phaserSwitch.running())
        {
            const double on = phaserSwitch.tick();
            phaser.process (l, r, phaserRate.tick() / rate, phaserDepth.tick(), phaserFeedback.tick(),
                            phaserMix.tick() * on, rate);
            if (! phaserSwitch.running()) phaser.reset();
        }
        if (delaySwitch.running())
        {
            const double on = delaySwitch.tick();
            const double time = delayTime.tick(), feedback = delayFeedback.tick(), mix = delayMix.tick() * on;
            delayCuts.tick();
            double* io[2] = { &l, &r };
            for (int side = 0; side < 2; ++side)
            {
                auto& line = delayLine[static_cast<std::size_t> (side)];
                const double echo = delayCuts.run (side, line.read (time));   // the cuts sit in the feedback path
                line.write (on * *io[side] + feedback * echo);   // so a new echo fades in too
                *io[side] += mix * (echo - *io[side]);
            }
            delayUsed = true;
        }
        else if (delayUsed)
        {
            for (auto& d : delayLine) d.clear();
            delayCuts.reset();
            delayUsed = false;
        }
        delay2.process (l, r, quarters, tempo);
        if (chorusSwitch.running())
        {
            const double on = chorusSwitch.tick();
            const double speed = chorusRate.tick(), depth = chorusDepth.tick(), feedback = chorusFeedback.tick();
            const double mix = chorusMix.tick() * on, f = flange.tick();
            const double base = lerp (0.007, 0.0003, f) * rate, range = lerp (0.018, 0.005, f) * rate;
            double* io[2] = { &l, &r };
            for (int side = 0; side < 2; ++side)
            {
                double p = chorusPhase + 0.25 * side;
                if (p >= 1.0) p -= 1.0;
                auto& line = chorusLine[static_cast<std::size_t> (side)];
                const double wet = line.read (std::max (2.0, base + range * depth * (0.5 + 0.5 * fast::sin2pi (p))));
                line.write (on * *io[side] + feedback * wet);
                *io[side] += mix * (wet - *io[side]);
            }
            chorusPhase += speed / rate;
            if (chorusPhase >= 1.0) chorusPhase -= 1.0;
            chorusUsed = true;
        }
        else if (chorusUsed)
        {
            for (auto& d : chorusLine) d.clear();
            chorusPhase = 0.0;
            chorusUsed = false;
        }
        left = static_cast<float> (l);
        right = static_cast<float> (r);
    }

private:
    EffectSettings settings {};
    Phaser phaser;
    CutFilters delayCuts;
    ModulatedDelay delay2;
    std::array<DelayLine, 2> delayLine, chorusLine;
    EffectSwitch phaserSwitch, delaySwitch, chorusSwitch;
    Smoothed phaserRate, phaserDepth, phaserFeedback, phaserMix, delayTime, delayFeedback, delayMix,
             chorusRate, chorusDepth, chorusFeedback, chorusMix, flange;
    double rate = 48000.0, chorusPhase = 0.0, lastTempo = 120.0;
    int ramp = 240, delayHalvings = 0;
    bool delayUsed = false, chorusUsed = false;
};
} // namespace synth
