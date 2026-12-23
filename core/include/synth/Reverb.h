#pragma once
// F16 master reverb: room, hall, plate, shimmer and extra-large space. One design (a
// pre-delay, four all-pass diffusers and eight delay lines mixed through each other)
// with different sizes, damping and diffusion. They are original and model no real
// room, unit or product. Every constant is a guess, not judged by ear.
// When off it is skipped, so the audio passes bit for bit. All memory is reserved in
// prepare(). HOW TO CHANGE a type: edit `shapes`.
// 1.3 (D069): a low cut and a high cut on the wet sound (12 dB/octave, off at the ends of
// their range), and an IR engine: the input convolved with an impulse the plug-in loads
// from the user's folder (synth/Convolution.h). Changing the type, the engine or the
// impulse fades the old tail out first, as a type change always did.
#include "synth/Convolution.h"
#include "synth/Effects.h"

#include <array>
#include <cmath>

namespace synth
{
class Reverb
{
public:
    static constexpr int lines = 8, diffusers = 4;

    // Reserves memory: not for the audio thread.
    void prepare (double newRate)
    {
        rate = newRate;
        for (auto& l : line) l.prepare (static_cast<int> (0.19 * rate));
        for (auto& d : diffuser) d.prepare (static_cast<int> (0.02 * rate));
        preDelay.prepare (static_cast<int> (0.06 * rate));
        shifter.prepare (static_cast<int> (0.08 * rate));
        wetCuts.prepare (rate);
        convolver.prepare (rate);
        empty = false;                                 // so clearTail() clears everything
        reset();
    }

    void reset() noexcept
    {
        clearTail();
        type = pendingType;
        convolver.adopt();
        amount.snap (wanted ? 1.0 : 0.0);
        configure();
    }

    // The IR engine's impulse: handed over by the loading thread (see Convolver).
    void offerImpulse (std::unique_ptr<ImpulseResponse> ir) noexcept { convolver.offer (std::move (ir)); }
    std::unique_ptr<ImpulseResponse> takeRetiredImpulse() noexcept    { return convolver.takeRetired(); }
    const ImpulseResponse* impulseInUse() const noexcept               { return convolver.impulse(); }

    void apply (const ReverbSettings& s, bool immediately) noexcept
    {
        wanted = s.on;
        pendingType = s.impulse ? irType : static_cast<int> (s.type);
        const int n = immediately ? 0 : static_cast<int> (0.02 * rate);
        mix.set (s.mix, n);
        wetCuts.set (s.lowCutHz, s.highCutHz, n);
        if (decay != s.decaySeconds)
        {
            decay = s.decaySeconds;
            configure();
        }
        if (immediately || ! amount.running())
        {
            if (type != pendingType || convolver.hasIncoming())
            {
                type = pendingType;
                clearTail();
                convolver.adopt();
                configure();
            }
        }
        if (immediately) amount.snap (wanted);
        else amount.set (wanted && type == pendingType, n);        // another type fades out first
    }

    bool isActive() const noexcept
    {
        return amount.running() || (wanted && (type != pendingType || (type == irType && convolver.hasIncoming())));
    }
    bool hasTail() const noexcept     { return ! empty; }

    void process (float& left, float& right) noexcept
    {
        // A new impulse while the IR engine plays: the old tail fades out first.
        if (type == irType && amount.target() > 0.0 && convolver.hasIncoming())
            amount.set (false, static_cast<int> (0.02 * rate));
        if (! amount.running())
        {
            if (type != pendingType || convolver.hasIncoming())
            {
                type = pendingType;
                clearTail();
                convolver.adopt();
                configure();
            }
            if (! wanted)
                return;
            amount.set (true, static_cast<int> (0.02 * rate));
        }
        const double on = amount.tick();
        const double m = mix.tick() * on;
        const double dryLeft = left, dryRight = right;
        const double input = 0.5 * (dryLeft + dryRight);
        if (input != 0.0)
        {
            empty = false;
            quiet = 0;
        }
        double wetL = 0.0, wetR = 0.0;
        if (type == irType)
        {
            if (! empty)
            {
                float l = 0.0f, r = 0.0f;
                convolver.process (static_cast<float> (on * input), l, r);
                wetL = l;
                wetR = r;
                // The tail is over once the input has been silent for the impulse's length
                // and the output is below -120 dBFS: then it is cleared to exact zero.
                if (input == 0.0 && std::max (std::abs (wetL), std::abs (wetR)) < 1.0e-6)
                {
                    if (++quiet > static_cast<int> (convolver.lengthInUse()) + static_cast<int> (0.1 * rate))
                        clearTail();
                }
                else
                    quiet = 0;
            }
        }
        else if (! empty)
        {
            const Shape& shape = shapes[static_cast<std::size_t> (type)];
            double x = preDelay.read (preSamples);
            preDelay.write (on * input);                       // so a new tail fades in too
            for (int i = 0; i < diffusers; ++i)
            {
                auto& d = diffuser[static_cast<std::size_t> (i)];
                const double delayed = d.read (diffuserSamples[static_cast<std::size_t> (i)]);
                const double in = x - shape.diffusion * delayed;
                d.write (in);
                x = delayed + shape.diffusion * in;
            }

            std::array<double, lines> out;
            for (std::size_t i = 0; i < lines; ++i)
            {
                const double y = line[i].read (lineSamples[i]);
                damped[i] = flushTiny (damped[i] + damping * (y - damped[i]));
                out[i] = damped[i] * gain[i];
            }
            wetL = outputGain * (out[0] - out[2] + out[4] - out[6]);
            wetR = outputGain * (out[1] - out[3] + out[5] - out[7]);

            if (shape.shimmer > 0.0)
            {
                // Shimmer: the tail, one octave up, fed back in. The tanh keeps it bounded.
                const double window = 0.05 * rate;
                const double a = shiftPhase, b = a < 0.5 ? a + 0.5 : a - 0.5;
                const double up = fast::sin2pi (0.5 * a) * shifter.read (2.0 + (1.0 - a) * window)
                                + fast::sin2pi (0.5 * b) * shifter.read (2.0 + (1.0 - b) * window);
                shifter.write (0.5 * (wetL + wetR));
                shiftPhase += 1.0 / window;
                if (shiftPhase >= 1.0) shiftPhase -= 1.0;
                x += shimmerAmount * fast::tanh (up);
            }

            // Hadamard mixing: keeps the energy, so only `gain` decides the decay.
            for (int half = 4; half > 0; half >>= 1)
                for (int start = 0; start < lines; start += half * 2)
                    for (int i = start; i < start + half; ++i)
                    {
                        const double p = out[static_cast<std::size_t> (i)], q = out[static_cast<std::size_t> (i + half)];
                        out[static_cast<std::size_t> (i)] = p + q;
                        out[static_cast<std::size_t> (i + half)] = p - q;
                    }
            double level = 0.0;
            for (std::size_t i = 0; i < lines; ++i)
            {
                const double v = x + out[i] * 0.35355339059327373;           // 1 / sqrt(8)
                line[i].write (v);
                level = std::max (level, std::abs (v));
            }
            // A finished tail is cleared, so silence is exact digital zero again.
            if (input == 0.0 && level < 1.0e-6)
            {
                if (++quiet > static_cast<int> (0.5 * rate))
                    clearTail();
            }
            else
                quiet = 0;
        }
        wetCuts.tick();
        if (wetCuts.isFiltering())
        {
            wetL = wetCuts.run (0, wetL);
            wetR = wetCuts.run (1, wetR);
        }
        left = static_cast<float> (dryLeft + m * (wetL - dryLeft));
        right = static_cast<float> (dryRight + m * (wetR - dryRight));
        if (! amount.running())
            clearTail();
    }

private:
    struct Shape
    {
        std::array<double, lines> milliseconds;
        double preDelayMs, dampingHz, diffusion, shimmer;
    };
    static constexpr std::array<Shape, numReverbTypes> shapes {{
        { { 11.3, 13.7, 16.9, 19.1, 21.7, 24.3, 27.1, 29.9 }, 3.0, 6500.0, 0.60, 0.0 },         // room
        { { 37.3, 43.1, 47.9, 53.3, 59.7, 67.1, 73.9, 83.3 }, 18.0, 5200.0, 0.68, 0.0 },        // hall
        { { 13.1, 17.3, 19.7, 23.9, 29.3, 31.7, 35.9, 41.1 }, 0.5, 11000.0, 0.75, 0.0 },        // plate
        { { 37.3, 43.1, 47.9, 53.3, 59.7, 67.1, 73.9, 83.3 }, 18.0, 7000.0, 0.68, 0.22 },       // shimmer
        { { 79.1, 89.7, 101.3, 113.9, 127.1, 139.7, 151.3, 167.9 }, 45.0, 3800.0, 0.70, 0.0 } }}; // space
    static constexpr double outputGain = 0.35;
// Much above 4 the shimmer holds a long tail up: measured, 10 did.
    static constexpr double shimmerScale = 4.0;

    static constexpr int irType = numReverbTypes;     // `type` when the IR engine is chosen

    void configure() noexcept
    {
        const Shape& s = shapes[static_cast<std::size_t> (type == irType ? 0 : type)];
        for (std::size_t i = 0; i < lines; ++i)
        {
            lineSamples[i] = std::max (2.0, std::floor (s.milliseconds[i] * 0.001 * rate));
            // -60 dB after `decay` seconds.
            gain[i] = std::pow (10.0, -3.0 * (lineSamples[i] / rate) / std::max (0.1, static_cast<double> (decay)));
        }
        // The octave-up feedback shrinks as the decay grows; a fixed amount would hold
        // a long tail up for ever.
        double meanGain = 0.0;
        for (double g : gain) meanGain += g / lines;
        shimmerAmount = s.shimmer * std::min (1.0, shimmerScale * (1.0 - meanGain));
        constexpr double diffuserMs[diffusers] = { 4.7, 3.6, 12.7, 9.3 };
        for (int i = 0; i < diffusers; ++i)
            diffuserSamples[static_cast<std::size_t> (i)] = std::floor (diffuserMs[i] * 0.001 * rate);
        preSamples = std::max (2.0, std::floor (s.preDelayMs * 0.001 * rate));
        damping = 1.0 - std::exp (-2.0 * pi * std::min (s.dampingHz, 0.45 * rate) / rate);
    }

    void clearTail() noexcept
    {
        if (! empty)
        {
            for (auto& l : line) l.clear();
            for (auto& d : diffuser) d.clear();
            preDelay.clear();
            shifter.clear();
            damped.fill (0.0);
            wetCuts.reset();
            convolver.clear();
        }
        shiftPhase = 0.0;
        quiet = 0;
        empty = true;
    }

    std::array<DelayLine, lines> line;
    std::array<DelayLine, diffusers> diffuser;
    DelayLine preDelay, shifter;
    std::array<double, lines> lineSamples {}, gain {}, damped {};
    std::array<double, diffusers> diffuserSamples {};
    EffectSwitch amount;
    Smoothed mix;
    CutFilters wetCuts;
    Convolver convolver;
    double rate = 48000.0, preSamples = 2.0, damping = 0.5, shiftPhase = 0.0, shimmerAmount = 0.0;
    float decay = 2.0f;
    int type = 0, pendingType = 0, quiet = 0;
    bool wanted = false, empty = false;
};
} // namespace synth
