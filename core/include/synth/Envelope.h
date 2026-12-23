#pragma once
// F04 delay, attack, hold, decay, sustain, release envelope.
// HOW TO CHANGE the curves: edit the three constants (guesses, not judged by ear).
#include "synth/Math.h"

namespace synth
{
struct EnvelopeSettings
{
    float delay = 0.0f, attack = 0.005f, hold = 0.0f, decay = 0.3f, sustain = 0.7f, release = 0.2f; // seconds; sustain 0..1
};

// Per-sample coefficients, shared by every voice of a layer.
struct EnvelopeRates
{
    static constexpr double attackTarget = 1.3;     // the attack curves towards this
    static constexpr double attackMark   = 0.99;    // level reached at the set attack time
    static constexpr double timeRatio    = 1.0e-3;  // -60 dB of the distance left at the set time
    static constexpr double snapRatio    = 1.0e-4;  // snap to the target at -80 dB

    long   delaySamples = 0, holdSamples = 0;
    double attackCoef = 0.0, decayCoef = 0.0, releaseCoef = 0.0;

    void set (const EnvelopeSettings& s, double sampleRate) noexcept
    {
        const auto samples = [sampleRate] (double seconds) { return std::max (1.0, seconds * sampleRate); };
        delaySamples = std::lround (std::max (0.0f, s.delay) * sampleRate);
        holdSamples  = std::lround (std::max (0.0f, s.hold) * sampleRate);
        attackCoef   = std::exp (-std::log (attackTarget / (attackTarget - attackMark)) / samples (s.attack));
        decayCoef    = std::exp (std::log (timeRatio) / samples (s.decay));
        releaseCoef  = std::exp (std::log (timeRatio) / samples (s.release));
    }
};

class Envelope
{
public:
    enum class Stage { idle, delay, attack, hold, decay, sustain, release };

    void reset() noexcept
    {
        stage_ = Stage::idle;
        level = 0.0;
        count = 0;
    }

    // Retriggers from the current level, so it does not click.
    void noteOn() noexcept
    {
        stage_ = Stage::delay;
        count = 0;
    }

    void noteOff() noexcept
    {
        if (stage_ == Stage::idle || stage_ == Stage::release)
            return;
        stage_ = Stage::release;
        start = level;
        remaining = 1.0;
        if (level <= 0.0)
            reset();
    }

    double tick (const EnvelopeRates& r, double sustainLevel) noexcept
    {
        switch (stage_)
        {
            case Stage::idle:
                break;

            case Stage::delay:
                if (count < r.delaySamples) { ++count; break; }
                stage_ = Stage::attack;
                [[fallthrough]];

            case Stage::attack:
                level = EnvelopeRates::attackTarget + (level - EnvelopeRates::attackTarget) * r.attackCoef;
                if (level >= 1.0)
                {
                    level = 1.0;
                    stage_ = Stage::hold;
                    count = 0;
                }
                break;

            case Stage::hold:
                if (count < r.holdSamples) { ++count; break; }
                stage_ = Stage::decay;
                start = level - sustainLevel;
                remaining = 1.0;
                [[fallthrough]];

            case Stage::decay:
                remaining *= r.decayCoef;
                if (remaining <= EnvelopeRates::snapRatio)
                {
                    stage_ = Stage::sustain;
                    level = sustainLevel;
                }
                else
                    level = sustainLevel + start * remaining;
                break;

            case Stage::sustain:
                level = sustainLevel;
                break;

            case Stage::release:
                remaining *= r.releaseCoef;
                if (remaining <= EnvelopeRates::snapRatio)
                    reset();
                else
                    level = start * remaining;
                break;
        }
        return level;
    }

    double value() const noexcept  { return level; }
    Stage  stage() const noexcept  { return stage_; }
    bool   isIdle() const noexcept { return stage_ == Stage::idle; }

private:
    Stage stage_ = Stage::idle;
    double level = 0.0, start = 0.0, remaining = 1.0;
    long count = 0;
};
} // namespace synth
