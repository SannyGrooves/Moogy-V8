#include "ui/Previews.h"
#include "synth/Effects.h"
#include "synth/Envelope.h"
#include "synth/Filters.h"
#include "synth/Lfo.h"
#include "synth/Math.h"

#include <cmath>
#include <complex>

namespace ui
{
std::vector<float> oscillatorPreview (const synth::OscillatorSettings& s, int points)
{
    std::vector<float> out;
    const double peak = std::min (0.98, 0.5 + 0.5 * static_cast<double> (s.shape));
    for (int i = 0; i < points; ++i)
    {
        const double x = 2.0 * i / std::max (1, points - 1);
        const double p = x - std::floor (x);
        double y = 0.0;
        if (s.wave == synth::Waveform::saw)
            y = 2.0 * p - 1.0;
        else if (s.wave == synth::Waveform::pulse)
            y = p < s.width ? 1.0 : -1.0;
        else
            y = p < peak ? -1.0 + 2.0 * p / peak : 1.0 - 2.0 * (p - peak) / (1.0 - peak);
        out.push_back (static_cast<float> (y));
    }
    return out;
}

std::vector<float> envelopePreview (const synth::EnvelopeSettings& s, int points)
{
    // Width of each stage: grows with the logarithm of its time.
    const auto width = [] (double seconds) { return seconds <= 0.0 ? 0.0 : 0.15 + std::log10 (1.0 + seconds * 100.0); };
    const double delay = width (s.delay), attack = width (s.attack), hold = width (s.hold),
                 decay = width (s.decay), sustain = 1.2, release = width (s.release);
    const double total = delay + attack + hold + decay + sustain + release;

    // Curve shapes come from the engine's own constants (Envelope.h).
    using R = synth::EnvelopeRates;
    const double attackLog = std::log (R::attackTarget / (R::attackTarget - R::attackMark));
    std::vector<float> out;
    for (int i = 0; i < points; ++i)
    {
        double t = total * i / std::max (1, points - 1);
        double level = 0.0;
        if (t < delay) level = 0.0;
        else if ((t -= delay) < attack)
            level = std::min (1.0, R::attackTarget * (1.0 - std::exp (-attackLog * t / attack)));
        else if ((t -= attack) < hold) level = 1.0;
        else if ((t -= hold) < decay)
            level = s.sustain + (1.0 - s.sustain) * std::exp (std::log (R::timeRatio) * t / decay);
        else if ((t -= decay) < sustain) level = s.sustain;
        else
        {
            t -= sustain;
            level = release > 0.0 ? s.sustain * std::exp (std::log (R::timeRatio) * t / release) : 0.0;
        }
        out.push_back (static_cast<float> (synth::clampd (level, 0.0, 1.0)));
    }
    return out;
}

std::vector<float> lfoPreview (synth::LfoWave wave, int points)
{
    synth::Lfo lfo;
    lfo.reset (7);
    std::vector<float> out;
    const double increment = 2.0 / std::max (1, points - 1);
    for (int i = 0; i < points; ++i)
    {
        if (wave == synth::LfoWave::sampleAndHold)
        {
            // Eight example steps over the two cycles.
            static constexpr float steps[] = { 0.45f, -0.7f, 0.1f, 0.85f, -0.35f, 0.6f, -0.9f, -0.05f };
            out.push_back (steps[std::min (7, i * 8 / std::max (1, points))]);
            continue;
        }
        out.push_back (static_cast<float> (lfo.value (wave)));
        lfo.advance (increment);
    }
    return out;
}

std::vector<float> filterPreview (const synth::LayerSettings& l, int filter, int points)
{
    const auto& f = filter == 0 ? l.svf : l.ladder;
    std::vector<float> out;
    for (int i = 0; i < points; ++i)
    {
        const double hz = responseMinHz * std::pow (responseMaxHz / responseMinHz, static_cast<double> (i) / std::max (1, points - 1));
        const std::complex<double> s (0.0, hz / f.cutoffHz);
        std::complex<double> h (1.0, 0.0);
        if (f.on && filter == 0)
        {
            const double k = synth::StateVariableFilter::dampingFor (f.resonance);
            const auto bottom = s * s + k * s + 1.0;
            switch (l.svfMode)
            {
                case synth::SvfMode::lowPass:  h = 1.0 / bottom; break;
                case synth::SvfMode::highPass: h = s * s / bottom; break;
                case synth::SvfMode::bandPass: h = k * s / bottom; break;
                case synth::SvfMode::notch:    h = (s * s + 1.0) / bottom; break;
            }
        }
        else if (f.on)
        {
            const auto stage = 1.0 / (1.0 + s);
            const auto four = stage * stage * stage * stage;
            h = four / (1.0 + synth::LadderFilter::feedbackFor (f.resonance) * four);
        }
        const double magnitude = std::abs (h);
        const double db = std::isfinite (magnitude) ? 20.0 * std::log10 (std::max (magnitude, 1.0e-9)) : responseTopDb;
        out.push_back (static_cast<float> (synth::clampd (db, responseBottomDb, responseTopDb)));
    }
    return out;
}

TubeCycle tubePreview (const synth::EffectSettings& e, int points)
{
    constexpr int period = static_cast<int> (tubePreviewRate / tubePreviewHz);   // 400 samples
    constexpr int settle = 40;                       // cycles first, so filters and sag have settled
    synth::TubeStage stage;
    stage.prepare (tubePreviewRate);
    stage.apply (e.tubeType, e.tubeSaturation, e.tubeWarmth, e.tubeColour, true, 1);
    std::vector<float> in (period), out (period);
    for (int n = 0; n < (settle + 1) * period; ++n)
    {
        const double x = tubePreviewPeak * std::sin (2.0 * synth::pi * (n % period) / period);
        double left = x, right = x;
        stage.process (left, right);
        if (n >= settle * period)
        {
            in[static_cast<std::size_t> (n - settle * period)] = static_cast<float> (x);
            out[static_cast<std::size_t> (n - settle * period)] = static_cast<float> (left);
        }
    }
    TubeCycle cycle;
    for (int i = 0; i < points; ++i)
    {
        const auto at = static_cast<std::size_t> (static_cast<long long> (i) * (period - 1) / std::max (1, points - 1));
        cycle.in.push_back (in[at]);
        cycle.out.push_back (out[at]);
    }
    return cycle;
}
} // namespace ui
