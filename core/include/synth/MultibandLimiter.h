#pragma once
// Output multiband compressor and peak smoother (docs/MULTIBAND_OUTPUT_PLAN.md).
// Runs at the host rate after the output level. It is the last stage: there is no limiter
// after it (the owner removed the F28 safety limiter on 8 December 2026), so with Dry/Wet
// below 100%, or peaks faster than it can follow, the output can go above 0 dBFS.
//
// 16 bands, centred evenly on a log scale from 20 Hz to 20 kHz (25 Hz to 16 kHz), one band
// apart (0.62 octave). It works like a dynamic equaliser:
//   1. EQ: one peaking filter per band with the band gain (only while it is not 0 dB).
//      Then Warmth: analog-style harmonics on the lows and mids (see below).
//   2. Detection: one band-pass per band (0 dB at its centre) measures each band's level.
//   3. Gain reduction: one more peaking filter per band, cut by that band's reduction. The
//      lowest and highest bands cut with a shelf instead, so what lies beyond them (20 Hz,
//      18 kHz) is turned down too.
// A peaking filter at 0 dB is exactly no filter, and a filter is only run while its gain or
// its memory is not zero. So with no EQ and no reduction the output is the input bit for
// bit, and a gain change on one band moves only that band's frequencies, in phase with the
// rest of the sound (a crossover split that is summed back would not).
//
// Auto (default) is Manual's compressor plus a peak catch: every band is compressed with the
// threshold, ratio, knee, attack and release (defaults -13.1 dB, 30:1, 5.9 dB, 0.1 ms,
// 500 ms, set by the owner on 9 December 2026), and on top of that the peak of the EQ'd
// output is compared with 0 dBFS; a band takes whichever reduction is larger.
// Peak catch: the peak of the EQ'd output is compared with 0 dBFS. If it goes over (soft knee), each band is turned down in
// proportion to how much it carries at that moment. Attack and release follow each band's
// frequency: about a quarter period to attack (at most 2.5 ms, half the lookahead), ten
// periods to release (5 ms at the top,
// 300 ms at the bottom), so low notes are not distorted by gain moving inside a cycle.
// Release is shortened for transient material and lengthened for sustained material.
// The band cuts overlap and the filters need time to settle, so the cuts alone fall short of
// what is needed. Auto therefore checks each output sample against what it intended for it
// (the input peak 5 ms earlier, cut by the reduction it asked for then, blended by Dry/Wet)
// and adds a trim to the needed reduction while the output is louder than intended, letting
// it go over about 300 ms. The trim works through the same band cuts: it is not a limiter.
// Bass optimize slows release further and eases reduction below 250 Hz.
//
// Manual: every band is a classic compressor with the user's threshold, ratio, knee,
// attack and release. Dry/Wet blends the compression (parallel compression); the EQ stays.
//
// Warmth (0 to 100%, default 16.5%): a soft, asymmetric curve, like a valve or transformer
// stage, on the part of the sound below about 2 kHz. Mostly 2nd harmonic with some 3rd. It
// grows with level (quiet sound stays almost clean) and with gain reduction (pushed harder,
// it colours more, as analog compressors do). Only the added harmonics are filtered (DC
// removed, little above about 2 kHz is driven), so the sound itself keeps its phase and
// level. At 35% a 0 dBFS sine gets its 2nd harmonic about 29 dB down. 0% is bit for bit.
//
// Lookahead: levels are measured on the live sound, and the cuts are applied to the sound
// delayed by 5 ms (lookaheadSeconds), so a cut is in place when its peak arrives. Each band
// holds its target reduction for the lookahead time before it may release. The delay runs
// even while the multiband is off, so the latency the plug-in reports never changes.
//
// No allocation, locks or I/O. Every state is fixed-size.
#include "synth/Math.h"

#include <array>
#include <cmath>
#include <cstddef>

namespace synth
{
constexpr int numMultibandBands = 16;

// HOW TO CHANGE ranges and defaults: here, in Patch.cpp (sanitise) and Parameters.cpp.
// They are guesses, not judged by ear.
struct MultibandSettings
{
    static constexpr float minThresholdDb = -30.0f, maxThresholdDb = 0.0f, defaultThresholdDb = -9.0f;
    static constexpr float minRatio = 1.0f, maxRatio = 30.0f, defaultRatio = 30.0f;
    static constexpr float minKneeDb = 0.0f, maxKneeDb = 24.0f, defaultKneeDb = 5.9f;
    static constexpr float minAttackMs = 0.1f, maxAttackMs = 100.0f, defaultAttackMs = 0.1f;
    static constexpr float minReleaseMs = 5.0f, maxReleaseMs = 1000.0f, defaultReleaseMs = 600.0f;
    static constexpr float defaultMix = 0.70f;         // D124 (9 December 2026): -9 dB, 30:1, 0.1 ms, 600 ms, 70%
    static constexpr float defaultBassOptimize = 0.0f, defaultWarmth = 0.165f;
    static constexpr float minBandGainDb = -12.0f, maxBandGainDb = 12.0f;

    bool  on = true;
    bool  automatic = true;                        // Auto or Manual
    float thresholdDb = defaultThresholdDb;        // both modes, dBFS
    float ratio = defaultRatio;                    // both modes
    float kneeDb = defaultKneeDb;                  // both modes
    float attackMs = defaultAttackMs;              // both modes
    float releaseMs = defaultReleaseMs;            // both modes
    float mix = defaultMix;                        // 0 dry .. 1 wet (the compression only)
    float bassOptimize = defaultBassOptimize;                     // 0..1, Auto only
    float warmth = defaultWarmth;                          // 0..1, analog harmonics, both modes
    std::array<float, numMultibandBands> bandGainDb {};
};

class MultibandLimiter
{
public:
    static constexpr int numBands = numMultibandBands;
    static constexpr double bandQ = 2.3;          // one band wide: 0.62 octave
    static constexpr double lookaheadSeconds = 0.005;
    static constexpr int maxLookahead = 4096;       // samples: 5 ms up to 800 kHz
    // After the input becomes silent: at most the lookahead plus the 20 ms silence gate
    // until the output is exact zero. Part of the tail the plug-in reports.
    static constexpr double letGoSeconds = lookaheadSeconds + 0.021;

    // The lookahead in samples at `rate`: the latency this stage adds.
    static int lookaheadSamples (double rate) noexcept
    {
        const double r = rate > 0.0 ? rate : 48000.0;
        return std::min (maxLookahead - 1, static_cast<int> (std::lround (lookaheadSeconds * r)));
    }

    // The centre of band b (0..15), in Hz, before any limit for low sample rates.
    static double centreHz (int b) noexcept { return 20.0 * std::pow (1000.0, (b + 0.5) / static_cast<double> (numBands)); }

    // Auto timing for band b, in seconds, before bass optimize and the material adapts it.
    // At most half the lookahead, so a cut is in place before its peak comes out.
    static double autoAttackSeconds (int b) noexcept  { return clampd (0.25 / centreHz (b), 0.0001, 0.5 * lookaheadSeconds); }
    static double autoReleaseSeconds (int b) noexcept { return clampd (10.0 / centreHz (b), 0.005, 0.300); }
    // 1 at 25 Hz and below, 0 at 250 Hz and above: how far bass optimize acts on band b.
    static double bassWeight (int b) noexcept { return clampd (std::log (250.0 / centreHz (b)) / std::log (10.0), 0.0, 1.0); }

    // Not for the audio thread while it is running.
    void prepare (double newSampleRate, int newRampSamples) noexcept
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
        rampSamples = newRampSamples > 0 ? newRampSamples : 1;
        for (int b = 0; b < numBands; ++b)
        {
            const auto i = static_cast<std::size_t> (b);
            const double w = 2.0 * pi * std::min (centreHz (b), 0.45 * sampleRate) / sampleRate;
            cosW[i] = std::cos (w);
            alpha[i] = std::sin (w) / (2.0 * bandQ);
            const double a0 = 1.0 + alpha[i];
            detect[i] = { alpha[i] / a0, 0.0, -alpha[i] / a0, -2.0 * cosW[i] / a0, (1.0 - alpha[i]) / a0 };
        }
        averageCoef = coefFor (0.2);
        trimReleaseCoef = coefFor (0.3);
        warmLowCoef = 1.0 - std::exp (-2.0 * pi * std::min (2000.0, 0.2 * sampleRate) / sampleRate);
        dcCoef = std::exp (-2.0 * pi * 10.0 / sampleRate);
        lookahead = lookaheadSamples (sampleRate);
        silenceSamples = static_cast<int> (0.02 * sampleRate) + lookahead;
        timingDirty = true;
        manualDirty = true;
        updateTiming();
        reset();
    }

    void reset() noexcept
    {
        resetBands();
        for (auto& line : delayLine)           // only here: going idle keeps the delayed sound
            line.fill (0.0);
        peakLine.fill (0.0);
        neededLine.fill (0.0);
        delayAt = 0;
        zeroRun = 0;
        warmth.snap (warmth.targetValue());
        clearWarmth();
    }

    // Auto aims at 0 dBFS.
    void setSettings (const MultibandSettings& s, bool immediately) noexcept
    {
        const int ramp = immediately ? 0 : rampSamples;
        amount.setTarget (s.on ? 1.0 : 0.0, ramp);
        mix.setTarget (clampd (s.mix, 0.0, 1.0), ramp);
        warmth.setTarget (clampd (s.warmth, 0.0, 1.0), ramp);
        for (int b = 0; b < numBands; ++b)
            eq[static_cast<std::size_t> (b)].setTarget (clampd (s.bandGainDb[static_cast<std::size_t> (b)],
                                                                MultibandSettings::minBandGainDb, MultibandSettings::maxBandGainDb), ramp);
        automatic = s.automatic;

        const double target = 0.0;
        const double knee = clampd (s.kneeDb, MultibandSettings::minKneeDb, MultibandSettings::maxKneeDb);
        const double bass = clampd (s.bassOptimize, 0.0, 1.0);
        if (target != autoTargetDb || knee != kneeDb || bass != bassAmount)
        {
            autoTargetDb = target;
            kneeDb = knee;
            bassAmount = bass;
            timingDirty = true;
            manualDirty = true;
        }
        const double threshold = clampd (s.thresholdDb, MultibandSettings::minThresholdDb, MultibandSettings::maxThresholdDb);
        const double ratio = clampd (s.ratio, MultibandSettings::minRatio, MultibandSettings::maxRatio);
        const double attack = clampd (s.attackMs, MultibandSettings::minAttackMs, MultibandSettings::maxAttackMs);
        const double release = clampd (s.releaseMs, MultibandSettings::minReleaseMs, MultibandSettings::maxReleaseMs);
        if (threshold != thresholdDb || ratio != ratioValue || attack != attackMs || release != releaseMs)
        {
            thresholdDb = threshold;
            ratioValue = ratio;
            attackMs = attack;
            releaseMs = release;
            manualDirty = true;
        }
        updateTiming();
    }

    // Analog warmth: harmonics of the part below about 2 kHz, added to the sound. The output
    // stage runs it before the output level, so that level stays a plain gain after it.
    // The input must be finite (the caller checks).
    void colour (float& left, float& right) noexcept
    {
        const double depth = amount.value() * warmth.tick();
        if (depth == 0.0 && ! warmActive)
            return;                                         // exactly nothing
        // Pushed harder while the compressor works: up to twice the drive at 6 dB reduction.
        const double push = 1.0 + clampd (lastReductionDb / 6.0, 0.0, 1.0);
        // Digital silence in: after 64 zero samples the DC blocker's tail fades out over
        // the ramp time, then the stage is cleared, so silence becomes exact silence.
        const bool silentIn = left == 0.0f && right == 0.0f;
        warmZeroRun = silentIn ? warmZeroRun + 1 : 0;
        const double fadeStep = 1.0 / static_cast<double> (std::max (1, rampSamples));
        warmFade = warmZeroRun > 64 ? std::max (0.0, warmFade - fadeStep) : std::min (1.0, warmFade + fadeStep);
        float* io[2] = { &left, &right };
        double memory = 0.0;
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto c = static_cast<std::size_t> (ch);
            const double in = *io[ch];
            warmLow[c] = flushTiny (warmLow[c] + warmLowCoef * (in - warmLow[c]));
            const double s = clampd (warmLow[c] * push, -2.0, 2.0);
            // Asymmetric curve: the square adds even harmonics (valve), the cube a little odd.
            const double added = depth * (0.2 * s * s - 0.1 * s * s * s);
            // Remove the DC the square makes, from the added part only.
            const double y = added - dcIn[c] + dcCoef * dcOut[c];
            dcIn[c] = added;
            dcOut[c] = flushTiny (y);
            *io[ch] = static_cast<float> (in + warmFade * y);
            memory += std::abs (warmLow[c]) + std::abs (dcIn[c]) + std::abs (dcOut[c]);
        }
        // Silence with nothing left to let go is cleared at once (no fade runs in silence,
        // so a note sounds the same whenever it starts).
        if ((silentIn && (warmFade == 0.0 || memory < 1.0e-12)) || (depth == 0.0 && memory < 1.0e-12))
        {
            clearWarmth();                                  // back to exactly nothing
            if (silentIn)
                left = right = 0.0f;
        }
        else
            warmActive = true;
    }

    // The input must be finite (the caller checks).
    void process (float& left, float& right) noexcept
    {
        const double a = amount.tick();
        const double wet = mix.tick();
        if (a == 0.0 && ! amount.isMoving())
        {
            bool ringing = false;           // a filter switched to 0 dB may still be letting go
            for (const auto& band : bands)
                ringing = ringing || band.eq.active || band.cut.active;
            if (! ringing)
            {
                for (auto& e : eq)
                    e.tick();
                if (! idle)
                    resetBands();          // fully off: forget everything, pass audio untouched
                double d[2] = { left, right };
                peakLine[static_cast<std::size_t> (delayAt)] = 0.0;
                neededLine[static_cast<std::size_t> (delayAt)] = 0.0;
                delay (d);                 // but still delayed, so the latency stays the same
                left = static_cast<float> (d[0]);
                right = static_cast<float> (d[1]);
                return;
            }
        }
        idle = false;
        double x[2] = { left, right };

        // 1. EQ.
        for (int b = 0; b < numBands; ++b)
        {
            auto& band = bands[static_cast<std::size_t> (b)];
            const double db = a * eq[static_cast<std::size_t> (b)].tick();
            peaking (b, band.eq, db, x);
        }

        // 2. Each band's level (stereo linked), its held peak and its slow average.
        const double peakNow = std::max (std::abs (x[0]), std::abs (x[1]));
        double loudest = 0.0;
        std::array<double, numBands> level;
        for (int b = 0; b < numBands; ++b)
        {
            const auto i = static_cast<std::size_t> (b);
            auto& band = bands[i];
            const double v = std::max (std::abs (run (x[0], detect[i], band.detect[0])), std::abs (run (x[1], detect[i], band.detect[1])));
            level[i] = v;
            band.peak = v > band.peak ? v : flushTiny (v + (band.peak - v) * peakCoef[i]);
            band.average = flushTiny (v + (band.average - v) * averageCoef);
            loudest = std::max (loudest, band.peak);
        }

        // Target gain reduction for each band, in dB (0 or below).
        std::array<double, numBands> target {};
        double neededNow = 0.0;
        if (automatic)
        {
            // Your compression first: every band against threshold and ratio (bass optimize
            // eases the bands below 250 Hz) ...
            for (int b = 0; b < numBands; ++b)
            {
                const auto i = static_cast<std::size_t> (b);
                compressed[i] = level[i] > manualStartLinear
                                    ? curve (20.0 * std::log10 (level[i]) - thresholdDb, kneeDb, 1.0 / ratioValue) * depthScale[i]
                                    : 0.0;
                target[i] = compressed[i];
            }
            // ... then the peak catch at 0 dBFS. A band takes whichever asks for more.
            if (peakNow > kneeStartLinear && loudest > 0.0)
            {
                neededNow = curve (20.0 * std::log10 (peakNow) - autoTargetDb, kneeDb, 0.0);
                // The trim, eased in over the first 3 dB so a light touch stays light.
                const double needed = neededNow - trimDb * clampd (-neededNow / 3.0, 0.0, 1.0);
                std::array<double, numBands> share;
                for (int b = 0; b < numBands; ++b)
                    share[static_cast<std::size_t> (b)] = bands[static_cast<std::size_t> (b)].peak / loudest;
                const auto w = [&share] (int k) { return k >= 0 && k < numBands ? share[static_cast<std::size_t> (k)] : 0.0; };
                for (int b = 0; b < numBands; ++b)
                {
                    // Neighbouring cuts overlap, so a band shares the work with loud neighbours.
                    const double overlap = 1.0 + overlapNear * (w (b - 1) + w (b + 1));
                    const auto i = static_cast<std::size_t> (b);
                    target[i] = std::min (compressed[i], needed * w (b) / overlap * depthScale[i]);
                }
            }
        }
        else
        {
            for (int b = 0; b < numBands; ++b)
            {
                const auto i = static_cast<std::size_t> (b);
                if (level[i] > manualStartLinear)
                    target[i] = curve (20.0 * std::log10 (level[i]) - thresholdDb, kneeDb, 1.0 / ratioValue);
            }
        }

        // The cuts act on the sound as it was `lookahead` samples ago. What Auto measured and
        // asked for then comes out of the same delay, for the trim below.
        const auto at = static_cast<std::size_t> (delayAt);
        const double peakThen = peakLine[at], neededThen = neededLine[at];
        peakLine[at] = peakNow;
        neededLine[at] = neededNow;
        delay (x);

        // 3. Hold each target for the lookahead (its peak is still on the way), smooth,
        // then cut each band by its reduction, blended by Dry/Wet.
        for (int b = 0; b < numBands; ++b)
        {
            const auto i = static_cast<std::size_t> (b);
            auto& band = bands[i];
            // Which part asked for this band's reduction last: the release follows it.
            if (target[i] < 0.0)
                band.compressorLeads = automatic && compressed[i] <= target[i] + 1.0e-9;
            if (target[i] <= band.held)
            {
                band.held = target[i];
                band.holdLeft = lookahead;
            }
            else if (band.holdLeft > 0)
                --band.holdLeft;
            else
                band.held = target[i];
            target[i] = band.held;
            double& r = band.reduction;
            if (target[i] < r)
                r = target[i] + (r - target[i]) * (automatic ? std::min (attackCoef[i], manualAttackCoef) : manualAttackCoef);
            else if (r < 0.0)
            {
                double coef = manualReleaseCoef;
                if (automatic && ! band.compressorLeads)
                {
                    // The peak catch leads (or nothing does): crest of the band: about 1.6 for a steady sine, 4 or more for a hit.
                    const double crest = band.average > 1.0e-9 ? band.peak / band.average : 1.6;
                    const double transient = clampd ((crest - 1.6) / 2.4, 0.0, 1.0);
                    coef = lerp (releaseSlowCoef[i], releaseFastCoef[i], transient);
                }
                else if (automatic)
                    coef = autoCompressReleaseCoef[i];              // your release, slower for bass
                r = target[i] + (r - target[i]) * coef;
                if (r > -1.0e-4)
                    r = 0.0;
            }
            double db = 0.0;
            if (r != 0.0)
            {
                const double blend = 1.0 + a * wet * (std::exp (r * dbToNeper) - 1.0);
                db = 20.0 * std::log10 (std::max (1.0e-6, blend));
            }
            if (b == 0 || b == numBands - 1)
                shelf (b, band.cut, db, x);
            else
                peaking (b, band.cut, db, x);
        }
        double most = 0.0;
        for (const auto& band : bands)
            most = std::min (most, band.reduction);
        lastReductionDb = -most;
        if (automatic)
        {
            // Louder than intended: trim up, about 0.2% of the error each sample (slow
            // enough not to overshoot through the 5 ms lookahead loop). Otherwise let go.
            const double outPeak = std::max (std::abs (x[0]), std::abs (x[1]));
            const double intended = peakThen * (1.0 + a * wet * (std::exp (neededThen * dbToNeper) - 1.0));
            if (neededThen < 0.0 && outPeak > intended && intended > 0.0)
                trimDb = std::min (maxTrimDb, trimDb + trimStep * 20.0 * std::log10 (outPeak / intended));
            else
                trimDb = flushTiny (trimDb * trimReleaseCoef);
        }
        else
            trimDb = 0.0;
        // Digital silence in gives digital silence out soon after: once the input has been
        // exactly zero for 64 samples plus the lookahead (so the delay holds only zeros) and
        // the filters' ringing is below -100 dBFS, or for 20 ms plus the lookahead, their
        // memory is cleared. (A lone zero sample is just a zero crossing.)
        if (left == 0.0f && right == 0.0f)
        {
            ++zeroRun;
            if ((zeroRun > 64 + lookahead && std::max (std::abs (x[0]), std::abs (x[1])) < 1.0e-5) || zeroRun > silenceSamples)
            {
                for (auto& band : bands)
                {
                    band.eq.state = {};
                    band.cut.state = {};
                    band.detect = {};
                    band.peak = band.average = 0.0;
                }
                x[0] = x[1] = 0.0;
            }
        }
        else
            zeroRun = 0;
        left = static_cast<float> (x[0]);
        right = static_cast<float> (x[1]);
    }

    // How far band b is turned down now, in dB (0 or more).
    double reductionDb (int b) const noexcept
    {
        return b >= 0 && b < numBands ? -bands[static_cast<std::size_t> (b)].reduction : 0.0;
    }
    bool isAutomatic() const noexcept { return automatic; }
    double autoTrimDb() const noexcept { return trimDb; }
    int lookaheadInUse() const noexcept { return lookahead; }

    // The static curve: gain change in dB (0 or below) for a level `over` dB above the
    // threshold, with a soft knee of `knee` dB. slope 0 is a limiter, 1/ratio a compressor.
    static double curve (double over, double knee, double slope) noexcept
    {
        const double fall = slope - 1.0;                // below 0
        if (knee > 0.0)
        {
            if (2.0 * over <= -knee) return 0.0;
            if (2.0 * over < knee)
            {
                const double x = over + 0.5 * knee;
                return fall * x * x / (2.0 * knee);
            }
        }
        else if (over <= 0.0)
            return 0.0;
        return fall * over;
    }

private:
    struct Coefs { double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0; };
    struct Stage { double s1 = 0.0, s2 = 0.0; };
    // A peaking filter that is skipped while its gain and memory are zero.
    struct Peak
    {
        Coefs c;
        std::array<Stage, 2> state {};
        double db = 0.0;                 // the gain `c` was made for
        bool active = false;
    };
    struct Band
    {
        Peak eq, cut;
        std::array<Stage, 2> detect {};
        double reduction = 0.0, peak = 0.0, average = 0.0, held = 0.0;
        int holdLeft = 0;
        bool compressorLeads = false;
    };

    static constexpr double dbToNeper = 0.11512925464970228;   // ln(10) / 20

    static double run (double x, const Coefs& c, Stage& s) noexcept
    {
        const double y = c.b0 * x + s.s1;
        s.s1 = flushTiny (c.b1 * x - c.a1 * y + s.s2);
        s.s2 = flushTiny (c.b2 * x - c.a2 * y);
        return y;
    }

    void peaking (int b, Peak& p, double db, double (&x)[2]) noexcept
    {
        if (db == 0.0 && ! p.active)
            return;                                         // exactly no filter
        const auto i = static_cast<std::size_t> (b);
        if (! p.active || std::abs (db - p.db) > 1.0e-3 || (db == 0.0 && p.db != 0.0))
        {
            // RBJ peaking equaliser. At 0 dB it is exactly 1.
            p.db = db;
            const double A = std::exp (db * dbToNeper * 0.5);
            const double a0 = 1.0 + alpha[i] / A;
            p.c = { (1.0 + alpha[i] * A) / a0, -2.0 * cosW[i] / a0, (1.0 - alpha[i] * A) / a0,
                    -2.0 * cosW[i] / a0, (1.0 - alpha[i] / A) / a0 };
        }
        p.active = true;
        for (int ch = 0; ch < 2; ++ch)
            x[ch] = run (x[ch], p.c, p.state[static_cast<std::size_t> (ch)]);
        if (p.db == 0.0)
        {
            double memory = 0.0;
            for (const auto& s : p.state)
                memory += std::abs (s.s1) + std::abs (s.s2);
            if (memory < 1.0e-12)
            {
                p.state = {};                               // back to exactly no filter
                p.active = false;
            }
        }
    }

    // A fixed delay of `lookahead` samples, both channels.
    void delay (double (&x)[2]) noexcept
    {
        if (lookahead <= 0)
            return;
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& line = delayLine[static_cast<std::size_t> (ch)];
            const double out = line[static_cast<std::size_t> (delayAt)];
            line[static_cast<std::size_t> (delayAt)] = x[ch];
            x[ch] = out;
        }
        delayAt = delayAt + 1 == lookahead ? 0 : delayAt + 1;
    }

    // The cut of the lowest band (a low shelf) or the highest (a high shelf), RBJ, slope 1,
    // at the band's centre. Skipped while its gain and memory are zero, like `peaking`.
    void shelf (int b, Peak& p, double db, double (&x)[2]) noexcept
    {
        if (db == 0.0 && ! p.active)
            return;
        const auto i = static_cast<std::size_t> (b);
        if (! p.active || std::abs (db - p.db) > 1.0e-3 || (db == 0.0 && p.db != 0.0))
        {
            p.db = db;
            const double A = std::exp (db * dbToNeper * 0.5), c = cosW[i];
            const double al = std::sqrt (1.0 - c * c) / std::sqrt (2.0), r = 2.0 * std::sqrt (A) * al;
            if (b == 0)
            {
                const double a0 = (A + 1.0) + (A - 1.0) * c + r;
                p.c = { A * ((A + 1.0) - (A - 1.0) * c + r) / a0, 2.0 * A * ((A - 1.0) - (A + 1.0) * c) / a0,
                        A * ((A + 1.0) - (A - 1.0) * c - r) / a0, -2.0 * ((A - 1.0) + (A + 1.0) * c) / a0,
                        ((A + 1.0) + (A - 1.0) * c - r) / a0 };
            }
            else
            {
                const double a0 = (A + 1.0) - (A - 1.0) * c + r;
                p.c = { A * ((A + 1.0) + (A - 1.0) * c + r) / a0, -2.0 * A * ((A - 1.0) + (A + 1.0) * c) / a0,
                        A * ((A + 1.0) + (A - 1.0) * c - r) / a0, 2.0 * ((A - 1.0) - (A + 1.0) * c) / a0,
                        ((A + 1.0) - (A - 1.0) * c - r) / a0 };
            }
        }
        p.active = true;
        for (int ch = 0; ch < 2; ++ch)
            x[ch] = run (x[ch], p.c, p.state[static_cast<std::size_t> (ch)]);
        if (p.db == 0.0)
        {
            double memory = 0.0;
            for (const auto& st : p.state)
                memory += std::abs (st.s1) + std::abs (st.s2);
            if (memory < 1.0e-12)
            {
                p.state = {};
                p.active = false;
            }
        }
    }

    void clearWarmth() noexcept
    {
        warmLow = {};
        dcIn = {};
        dcOut = {};
        warmActive = false;
        warmFade = 1.0;
        warmZeroRun = 0;
    }
    void resetBands() noexcept
    {
        for (auto& band : bands)
            band = Band();
        idle = true;
        mix.snap (mix.targetValue());
        amount.snap (amount.targetValue());
        for (auto& e : eq)
            e.snap (e.targetValue());
        lastReductionDb = 0.0;
        trimDb = 0.0;
    }

    // Time to cover 90% of a change.
    double coefFor (double seconds) const noexcept
    {
        return std::exp (std::log (0.1) / std::max (1.0, seconds * sampleRate));
    }

    void updateTiming() noexcept
    {
        if (timingDirty)
        {
            timingDirty = false;
            kneeStartLinear = std::pow (10.0, (autoTargetDb - 0.5 * kneeDb) / 20.0);
            for (int b = 0; b < numBands; ++b)
            {
                const auto i = static_cast<std::size_t> (b);
                const double bassPart = bassAmount * bassWeight (b);
                const double release = autoReleaseSeconds (b) * (1.0 + bassPart);
                attackCoef[i] = coefFor (autoAttackSeconds (b));
                releaseFastCoef[i] = coefFor (release * 0.5);
                releaseSlowCoef[i] = coefFor (release * 1.5);
                depthScale[i] = 1.0 - 0.25 * bassPart;
                // Holds a band's peak across about two of its cycles.
                peakCoef[i] = coefFor (std::max (0.001, 2.0 / centreHz (b)));
            }
        }
        if (manualDirty)
        {
            manualDirty = false;
            manualStartLinear = std::pow (10.0, (thresholdDb - 0.5 * kneeDb) / 20.0);
            manualAttackCoef = coefFor (attackMs * 0.001);
            manualReleaseCoef = coefFor (releaseMs * 0.001);
            for (int b = 0; b < numBands; ++b)
                autoCompressReleaseCoef[static_cast<std::size_t> (b)] = coefFor (releaseMs * 0.001 * (1.0 + bassAmount * bassWeight (b)));
        }
    }

    double sampleRate = 48000.0;
    int rampSamples = 240, zeroRun = 0, silenceSamples = 2400, lookahead = 240, delayAt = 0;
    std::array<std::array<double, maxLookahead>, 2> delayLine {};
    std::array<double, maxLookahead> peakLine {}, neededLine {};
    static constexpr double maxTrimDb = 12.0, trimStep = 0.002;
    // How much a loud neighbour band takes off a band's share (their cuts overlap).
    static constexpr double overlapNear = 0.1;
    double trimDb = 0.0, trimReleaseCoef = 0.9999;
    std::array<double, numBands> cosW {}, alpha {};
    std::array<Coefs, numBands> detect {};
    std::array<Band, numBands> bands {};

    std::array<double, numBands> compressed {}, autoCompressReleaseCoef {};
    std::array<double, numBands> attackCoef {}, releaseFastCoef {}, releaseSlowCoef {}, depthScale {}, peakCoef {};
    std::array<Ramp, numBands> eq {};                 // dB, start at 0
    Ramp mix = startAt (MultibandSettings::defaultMix), amount = unity(), warmth = startAt (MultibandSettings::defaultWarmth);
    std::array<double, 2> warmLow {}, dcIn {}, dcOut {};
    double warmLowCoef = 0.4, dcCoef = 0.999, lastReductionDb = 0.0;
    bool warmActive = false;
    double warmFade = 1.0;
    int warmZeroRun = 0;
    double averageCoef = 0.999;

    bool automatic = true, idle = true, timingDirty = true, manualDirty = true;
    double autoTargetDb = 0.0, kneeDb = MultibandSettings::defaultKneeDb, bassAmount = MultibandSettings::defaultBassOptimize;
    double thresholdDb = MultibandSettings::defaultThresholdDb, ratioValue = MultibandSettings::defaultRatio;
    double attackMs = MultibandSettings::defaultAttackMs, releaseMs = MultibandSettings::defaultReleaseMs;
    double kneeStartLinear = 1.0, manualStartLinear = 1.0, manualAttackCoef = 0.9, manualReleaseCoef = 0.999;

    static Ramp unity() noexcept { Ramp r; r.snap (1.0); return r; }
    static Ramp startAt (double v) noexcept { Ramp r; r.snap (v); return r; }
};
} // namespace synth
