#pragma once
// The last steps after the layers are mixed, at the host rate, in this order:
// fixed delay (pads the latency), analog warmth, output level, multiband compressor. The
// multiband (with its 5 ms lookahead) is the last stage: there is no limiter after it.
#include "synth/MultibandLimiter.h"
#include "synth/Math.h"

#include <array>
#include <cmath>
#include <cstddef>

namespace synth
{
class OutputStage
{
public:
    static constexpr int    maxPadding = 32;
    static constexpr double offDb = -60.0, maxLevelDb = 6.0;     // offDb and below is silence

    static double gainFor (double db) noexcept
    {
        if (db <= offDb) return 0.0;
        return db == 0.0 ? 1.0 : std::pow (10.0, db / 20.0);
    }

    // Not for the audio thread while it is running.
    void prepare (double hostRate, int paddingSamples, double rampSeconds) noexcept
    {
        padding = paddingSamples < 0 ? 0 : (paddingSamples > maxPadding ? maxPadding : paddingSamples);
        rampSamples = std::max (1, static_cast<int> (std::lround (rampSeconds * hostRate)));
        flushFade = std::max (1, static_cast<int> (std::lround (flushFadeSeconds * hostRate)));
        multiband.prepare (hostRate, rampSamples);
        reset();
    }

    void reset() noexcept
    {
        line[0].fill (0.0f);
        line[1].fill (0.0f);
        write = 0;
        gain.snap (gain.targetValue());
        multiband.reset();
        flushArmed = false;
        flushQuiet = 0;
        flushGain.snap (1.0);
    }

    // A sound switch has just finished: the old voices are silent. The multiband's band
    // filters and the warmth stage would otherwise ring on for up to 20 ms plus the lookahead
    // (crashreport B2). While the input stays quiet, the last `flushFade` samples of the old
    // sound's lookahead are faded out and the stage is then cleared, so the output is exact
    // silence by the end of the lookahead. Sound arriving first cancels it: nothing is cut.
    void settleAfterSwitch() noexcept
    {
        flushArmed = true;
        flushQuiet = 0;
        flushSinceArm = 0;
    }

    void setLevel (double db, bool immediately) noexcept
    {
        const double target = std::isfinite (db) ? gainFor (clampd (db, offDb, maxLevelDb)) : 1.0;
        if (immediately) gain.snap (target);
        else gain.setTarget (target, rampSamples);
    }

    // Returns false if a non-finite value had to be replaced (by 0).
    bool process (float& left, float& right) noexcept
    {
        if (padding > 0)
        {
            const auto at = static_cast<std::size_t> (write);
            const float delayedLeft = line[0][at], delayedRight = line[1][at];
            line[0][at] = left;
            line[1][at] = right;
            left = delayedLeft;
            right = delayedRight;
            write = write + 1 == padding ? 0 : write + 1;
        }
        bool finite = true;
        if (! std::isfinite (left))  { left = 0.0f;  finite = false; }
        if (! std::isfinite (right)) { right = 0.0f; finite = false; }
        if (! finite)
            multiband.reset();                          // forget what led to the bad value
        bool clearNow = false;
        if (flushArmed)
        {
            ++flushSinceArm;
            if (std::abs (left) >= flushQuietLevel || std::abs (right) >= flushQuietLevel)
            {
                if (flushSinceArm <= flushGraceSamples)
                    flushQuiet = 0;                     // the old sound's last samples, delayed by the downsampler
                else
                {
                    flushArmed = false;                 // new sound: let it through untouched
                    if (flushGain.isMoving() || flushGain.value() != 1.0)
                        flushGain.setTarget (1.0, flushReturnSamples);
                }
            }
            else
            {
                const int span = std::max (1, multiband.lookaheadInUse());
                const int fade = std::min (flushFade, span);
                ++flushQuiet;
                if (flushQuiet > span - fade)
                    flushGain.snap (flushCurve (static_cast<double> (span - flushQuiet) / fade));
                if (flushQuiet >= span)
                {
                    clearNow = true;
                    flushArmed = false;
                }
            }
        }
        multiband.colour (left, right);                 // analog warmth, before the level
        const double g = gain.tick();
        if (g != 1.0)                                   // 0 dB leaves audio bit-exact
        {
            left  = g == 0.0 ? 0.0f : static_cast<float> (left * g);
            right = g == 0.0 ? 0.0f : static_cast<float> (right * g);
        }
        multiband.process (left, right);
        if (flushArmed || flushGain.isMoving() || flushGain.value() != 1.0)
        {
            const double f = flushGain.tick();
            left = f == 0.0 ? 0.0f : static_cast<float> (left * f);
            right = f == 0.0 ? 0.0f : static_cast<float> (right * f);
        }
        if (clearNow)
        {
            multiband.reset();                          // band filters, warmth and the lookahead
            flushGain.snap (1.0);
            left = right = 0.0f;
        }
        return finite;
    }

    int paddingSamples() const noexcept { return padding; }
    // Everything this stage delays the sound by: the padding and the lookahead.
    int latencySamples() const noexcept { return padding + multiband.lookaheadInUse(); }

    MultibandLimiter multiband;

private:
    std::array<std::array<float, maxPadding>, 2> line {};
    Ramp gain = unity();
    int padding = 0, write = 0, rampSamples = 240;
    // settleAfterSwitch(): below -60 dBFS counts as quiet (the downsampler's last
    // samples after the voices stop are smaller than this).
    static constexpr float flushQuietLevel = 1.0e-3f;
    static constexpr double flushFadeSeconds = 1.0 / 750.0;    // 64 samples at 48 kHz
    static constexpr int flushReturnSamples = 32;
    static constexpr int flushGraceSamples = 64;       // longer than the downsampler's delay
    Ramp flushGain = unity();
    int flushFade = 64, flushQuiet = 0, flushSinceArm = 0;
    bool flushArmed = false;

    // The gain with the share `left` (1 to 0) of the flush fade still to go. The voices' own
    // fade is still falling to zero here, and a straight ramp on top of it doubles its slope:
    // a click with one voice. This curve holds back until the sound is nearly gone, so on a
    // sound that falls in a straight line the slope grows by at most `flushBend`.
    static double flushCurve (double left) noexcept
    {
        return left <= 0.0 ? 0.0 : (1.0 + flushBend) * left / (left + flushBend);
    }
    static constexpr double flushBend = 0.2;

    static Ramp unity() noexcept { Ramp r; r.snap (1.0); return r; }
};
} // namespace synth
