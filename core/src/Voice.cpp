#include "synth/Voice.h"

#include <limits>

namespace synth
{
namespace
{
    // Full-depth ranges (see docs/PHASE_1_PLAN.md). HOW TO CHANGE: edit here.
    constexpr double pitchRangeSemitones = 24.0;
    constexpr double octaveRange = 5.0;             // cutoff, LFO rate, envelope 2 amount
    constexpr double widthRange = 0.45;
    // F12, a guess: at 100% the modulator moves the frequency by up to 4 times itself, in
    // both directions (through zero). The control is squared for finer low settings.
    constexpr double maxFmDeviation = 4.0;
    constexpr double filterFmFullDepthHz = 1000.0;

    // Fade-out curve: gain = 1.5 - 0.5 * 3^t for t from 0 to 1. It starts gently, because
    // the slope of a fade adds to the slope of the waveform where the gain is high. A straight
    // line gave 1.68 x the allowed measure of 1.5 for one voice. Not judged by ear.
    constexpr double fadeCurveEnd = 3.0;

    void addRoutes (const LiveRouteList& list, const LayerState& ls, const double* sources, double* mod) noexcept
    {
        for (const LiveRoute& r : list)
        {
            double amount = ls.routes[static_cast<std::size_t> (r.slot)].depth.value() * sources[r.source];
            if (r.via != 0)
            {
                const double v = sources[r.via];
                amount *= clampd (r.viaTwoSided ? 0.5 * (v + 1.0) : v, 0.0, 1.0);
            }
            mod[r.dest] += amount;
        }
    }
}

void Voice::clear() noexcept
{
    state = State::free;
    keyDown = pedalHeld = releasing = false;
    filters.reset();
    for (auto& e : env)
        e.reset();
    lastLoudness = 0.0;
    faultRequested = false;
}

void Voice::start (std::uint64_t seed, int noteNumber, double velocity01, double startPitch,
                   int unisonIndex, int unisonCount, double polyPressure01, const LayerState& layerState) noexcept
{
    clear();
    state = State::active;
    note = noteNumber;
    indexInUnison = unisonIndex;
    lastOscillator.fill (0.0);
    lfoAge.fill (0);
    lfoReleased.fill (0);

    Random random;
    random.seed (seed);
    for (int o = 0; o < numOscillators; ++o)
    {
        auto& x = osc[static_cast<std::size_t> (o)];
        x.reset (random.unipolar());
        x.setWaveform (layerState.settings.osc[static_cast<std::size_t> (o)].wave, 0);
        cachedPitch[static_cast<std::size_t> (o)] = std::numeric_limits<double>::max();
    }
    noise.reset (random.next());
    for (auto& l : lfo)
        l.reset (random.next());
    cachedLfoOctaves.fill (std::numeric_limits<double>::max());

    velocity.snap (velocity01);
    polyPressure.snap (polyPressure01);
    pitch = pitchTarget = startPitch;
    glideLeft = 0;
    unisonPosition = unisonCount > 1 ? 2.0 * unisonIndex / (unisonCount - 1) - 1.0 : 0.0;
    unisonGain = 1.0 / std::sqrt (static_cast<double> (unisonCount));
    fadeGain = 1.0;
    fadeCurve = 1.0;
    fadeRatio = 1.0;
    svfCache = {};
    ladderCache = {};

    previous.fill (0.0);
    previous[static_cast<int> (ModSource::velocity)] = velocity01;
    previous[static_cast<int> (ModSource::key)] = clampd ((noteNumber - 60) / 60.0, -1.0, 1.0);
    for (auto& e : env)
        e.noteOn();
}

void Voice::retrigger (double velocity01, int rampSamples) noexcept
{
    velocity.setTarget (velocity01, rampSamples);
    for (auto& e : env)
        e.noteOn();
    for (auto& l : lfo)
        l.restart();
    lfoAge.fill (0);
    lfoReleased.fill (0);
}

void Voice::release() noexcept
{
    keyDown = pedalHeld = false;
    releasing = true;
    for (auto& e : env)
        e.noteOff();
}

void Voice::startFade (int fadeSamples) noexcept
{
    state = State::fading;
    keyDown = pedalHeld = false;
    // fadeCurve goes from 1 to fadeCurveEnd in fadeSamples equal ratios.
    fadeRatio = std::pow (fadeCurveEnd, 1.0 / std::max (1, fadeSamples));
}

void Voice::glideTo (double targetPitch, long samples) noexcept
{
    pitchTarget = targetPitch;
    if (samples <= 0 || targetPitch == pitch)
    {
        pitch = targetPitch;
        glideLeft = 0;
        return;
    }
    glideLeft = samples;
    pitchStep = (targetPitch - pitch) / static_cast<double> (samples);
}

void Voice::beginSample (const LayerState& ls, const GlobalSources& g, double sampleRate, int rampSamples,
                         VoiceFrame& frame) noexcept
{
    const LayerSettings& settings = ls.settings;

    if (glideLeft > 0)
        pitch = (--glideLeft == 0) ? pitchTarget : pitch + pitchStep;

    // 1. Envelopes
    std::array<double, numModSources> source {};
    for (int e = 0; e < numEnvelopes; ++e)
        source[static_cast<std::size_t> (static_cast<int> (ModSource::envelope1) + e)]
            = env[static_cast<std::size_t> (e)].tick (ls.envelopeRates[static_cast<std::size_t> (e)], ls.value (control::sustain + e));

    const double velocityNow = velocity.tick();
    source[static_cast<int> (ModSource::velocity)] = velocityNow;
    source[static_cast<int> (ModSource::key)] = clampd ((note - 60) / 60.0, -1.0, 1.0);
    source[static_cast<int> (ModSource::modWheel)] = g.modWheel;
    source[static_cast<int> (ModSource::pitchBend)] = g.pitchBend;
    source[static_cast<int> (ModSource::channelPressure)] = g.channelPressure;
    source[static_cast<int> (ModSource::polyPressure)] = polyPressure.tick();
    source[static_cast<int> (ModSource::padX)] = g.padX;
    source[static_cast<int> (ModSource::padY)] = g.padY;

    std::array<double, numModDests> mod {};

    // 2. LFO rates use the previous sample's sources, which defines feedback among LFOs.
    addRoutes (ls.lfoRateRoutes, ls, previous.data(), mod.data());
    for (int i = 0; i < numLfos; ++i)
    {
        const auto& s = settings.lfo[static_cast<std::size_t> (i)];
        auto& l = lfo[static_cast<std::size_t> (i)];
        const double change = mod[static_cast<std::size_t> (static_cast<int> (ModDest::lfo1Rate) + i)];
        const auto idx = static_cast<std::size_t> (i);
        double hz = s.sync ? syncedLfoHz (s.division, g.tempo) : 0.0;
        if (! s.sync)
        {
            const double octaves = ls.value (control::lfoRate + i) + octaveRange * change;
            if (octaves != cachedLfoOctaves[idx])
            {
                cachedLfoOctaves[idx] = octaves;
                cachedLfoHz[idx] = std::exp2 (octaves);
            }
            hz = cachedLfoHz[idx];
        }
        else if (change != 0.0)
            hz *= std::exp2 (octaveRange * change);

        // F13. With every motion control at 0, `value` is the F04 value, bit for bit.
        double value = l.value (s.wave);
        bool waiting = false;
        const long age = lfoAge[idx];
        if (s.delaySeconds > 0.0f || s.fadeInSeconds > 0.0f)
        {
            const double since = static_cast<double> (age) - static_cast<double> (s.delaySeconds) * sampleRate;
            if (since < 0.0)
            {
                waiting = true;                      // silent, and the cycle has not started
                value = 0.0;
            }
            else if (since < static_cast<double> (s.fadeInSeconds) * sampleRate)
                value *= since / (static_cast<double> (s.fadeInSeconds) * sampleRate);
        }
        if (releasing && s.fadeOutSeconds > 0.0f)
            value *= std::max (0.0, 1.0 - static_cast<double> (lfoReleased[idx]++)
                                             / (static_cast<double> (s.fadeOutSeconds) * sampleRate));
        else if (! releasing)
            lfoReleased[idx] = 0;
        ++lfoAge[idx];
        if (s.variation > 0.0f)
        {
            value *= l.sizeFactor (s.variation);
            if (! s.sync)                            // a synced LFO keeps its time; only its size varies
                hz *= l.speedFactor (s.variation);
        }
        source[static_cast<std::size_t> (static_cast<int> (ModSource::lfo1) + i)] = value;
        lfoHzNow[idx] = clampd (hz, minLfoHz, maxLfoHz);
        if (! waiting)
            l.advance (lfoHzNow[idx] / sampleRate);
    }

    // 3. All other destinations use this sample's sources.
    addRoutes (ls.otherRoutes, ls, source.data(), mod.data());
    previous = source;
    const auto modAt = [&mod] (ModDest d, int offset = 0) noexcept { return mod[static_cast<std::size_t> (static_cast<int> (d) + offset)]; };

    // 4. Oscillators and mixer
    const double bendSemitones = g.pitchBend * g.bendRange;
    const double detuneSemitones = unisonPosition * ls.value (control::detune) * 0.01;
    SyncPoint masterWrap;
    double mix = 0.0;
    const auto modulators = lastOscillator;          // F12: always the previous sample
    for (int o = 0; o < numOscillators; ++o)
    {
        const auto idx = static_cast<std::size_t> (o);
        const auto& s = settings.osc[idx];
        auto& x = osc[idx];
        x.setWaveform (s.wave, rampSamples);

        const double p = pitch + 12.0 * s.octave + ls.value (control::semitones + o) + detuneSemitones
                       + bendSemitones + pitchRangeSemitones * modAt (ModDest::osc1Pitch, o);
        if (p != cachedPitch[idx])
        {
            cachedPitch[idx] = p;
            cachedIncrement[idx] = 440.0 * std::exp2 ((p - 69.0) / 12.0) / sampleRate;
        }
        const double shape = clampd (ls.value (control::shape + o) + modAt (ModDest::osc1Shape, o), 0.0, 1.0);
        const double width = clampd (ls.value (control::width + o) + widthRange * modAt (ModDest::osc1Width, o), 0.05, 0.95);
        const double level = clampd (ls.value (control::level + o) + modAt (ModDest::osc1Level, o), 0.0, 1.0);

        double increment = cachedIncrement[idx];
        if (s.fmFrom > 0)
        {
            const double amount = clampd (ls.value (control::fmAmount + o) + modAt (ModDest::osc1Fm, o), 0.0, 1.0);
            if (amount > 0.0)
                increment *= 1.0 + maxFmDeviation * amount * amount
                                       * modulators[static_cast<std::size_t> (s.fmFrom - 1)];
        }
        if (s.source != OscSource::analog && s.table != nullptr)
        {
            x.setTable (s.table, rampSamples);
            x.setTableRead (clampd (ls.value (control::position + o) + modAt (ModDest::osc1Position, o), 0.0, 1.0),
                            increment);
        }
        else
            x.setTable (nullptr, rampSamples);

        const double y = x.process (increment, shape, width,
                                    o > 0 && s.sync ? &masterWrap : nullptr,
                                    o == 0 ? &masterWrap : nullptr);
        mix += level * y;
        lastOscillator[idx] = y;
    }
    mix += clampd (ls.value (control::noise) + modAt (ModDest::noiseLevel), 0.0, 1.0) * g.noiseGain * noise.process();
    mix = driveStage.process (mix, clampd (ls.value (control::drive) + modAt (ModDest::mixerDrive), 0.0, 1.0));

    // 5. Filter settings (the filters themselves run in filterSample)
    FilterPair::Routing& routing = frame.routing;
    routing.svfOn = ls.value (control::svfOn);
    routing.ladderOn = ls.value (control::ladderOn);
    routing.series = ls.value (control::series);
    for (int m = 0; m < numSvfModes; ++m)
        routing.modeWeight[m] = ls.value (control::svfWeight + m);

    const double envelope2 = source[static_cast<int> (ModSource::envelope2)];
    const double keyOctaves = (pitch - 60.0) / 12.0;
    const double filterModulator = settings.filterFmFrom > 0
        ? clampd (modulators[static_cast<std::size_t> (settings.filterFmFrom - 1)], -1.5, 1.5) : 0.0;
    // Fast, deep cutoff modulation folds back as noise. Above a 1 kHz modulator the
    // greatest depth shrinks in proportion to its pitch (measured for T05; a guess).
    double filterFmLimit = octaveRange;
    if (settings.filterFmFrom > 0)
    {
        const double hz = std::abs (cachedIncrement[static_cast<std::size_t> (settings.filterFmFrom - 1)]) * sampleRate;
        if (hz > filterFmFullDepthHz)
            filterFmLimit = octaveRange * filterFmFullDepthHz / hz;
    }
    const auto octavesFor = [&] (int cutoff, int tracking, int amount, ModDest dest, int fm) noexcept
    {
        double octaves = ls.value (cutoff) + ls.value (tracking) * keyOctaves
                       + octaveRange * (ls.value (amount) * envelope2 + modAt (dest));
        if (settings.filterFmFrom > 0)
            octaves += std::min (octaveRange * ls.value (fm), filterFmLimit) * filterModulator;
        return octaves;
    };
    if (routing.svfOn > 0.0)
    {
        const double octaves = octavesFor (control::svfCutoff, control::svfKeyTracking, control::svfEnvelope, ModDest::svfCutoff,
                                          control::svfFm);
        const double res = clampd (ls.value (control::svfResonance) + modAt (ModDest::svfResonance), 0.0, 1.0);
        if (octaves != svfCache.octaves || res != svfCache.resonance)
        {
            if (octaves != svfCache.octaves)
                svfCache.g = filterG (limitCutoff (std::exp2 (octaves), sampleRate), sampleRate);
            if (res != svfCache.resonance)
                svfCache.k = StateVariableFilter::dampingFor (res);
            svfCache.octaves = octaves;
            svfCache.resonance = res;
            filters.svf.set (svfCache.g, svfCache.k);
        }
    }
    if (routing.ladderOn > 0.0)
    {
        const double octaves = octavesFor (control::ladderCutoff, control::ladderKeyTracking, control::ladderEnvelope,
                                          ModDest::ladderCutoff, control::ladderFm);
        const double res = clampd (ls.value (control::ladderResonance) + modAt (ModDest::ladderResonance), 0.0, 1.0);
        if (octaves != ladderCache.octaves || res != ladderCache.resonance)
        {
            if (octaves != ladderCache.octaves)
                ladderCache.g = filterG (limitCutoff (std::exp2 (octaves), sampleRate), sampleRate);
            ladderCache.k = LadderFilter::feedbackFor (res);
            ladderCache.octaves = octaves;
            ladderCache.resonance = res;
            filters.ladder.set (ladderCache.g, ladderCache.k);
        }
    }
    frame.mix = mix;
    frame.velocityGain = 1.0 - ls.value (control::velocitySensitivity) * (1.0 - velocityNow);
    frame.ampMod = clampd (1.0 + modAt (ModDest::ampLevel), 0.0, 2.0);
    frame.envelope1 = source[static_cast<int> (ModSource::envelope1)];
    frame.panning = clampd (modAt (ModDest::pan), -1.0, 1.0);
}

bool Voice::finishSample (const VoiceFrame& frame, double filtered, float& left, float& right, bool& faulted) noexcept
{
    // 6. Level and pan
    lastLoudness = frame.envelope1 * frame.velocityGain * frame.ampMod * unisonGain * fadeGain;
    double out = filtered * voiceHeadroom * lastLoudness;

    if (faultRequested)
        out = std::numeric_limits<double>::quiet_NaN();

    if (! std::isfinite (out))
    {
        faulted = true;
        clear();
        return false;
    }

    left  += static_cast<float> (out * std::min (1.0, 1.0 - frame.panning));
    right += static_cast<float> (out * std::min (1.0, 1.0 + frame.panning));

    if (state == State::fading)
    {
        fadeCurve *= fadeRatio;
        fadeGain = (fadeCurveEnd - fadeCurve) / (fadeCurveEnd - 1.0);
        if (fadeGain <= 1.0e-6)
        {
            clear();
            return false;
        }
    }
    if (env[0].isIdle())
    {
        clear();
        return false;
    }
    return true;
}
void Voice::describe (const LayerState& ls, const GlobalSources&, DisplaySnapshot& out) const noexcept
{
    // The amount each live route adds, exactly as the voice adds it.
    std::array<double, numModDests> mod {};
    out.route.fill (0.0f);
    for (const auto* list : { &ls.lfoRateRoutes, &ls.otherRoutes })
        for (const LiveRoute& r : *list)
        {
            double amount = ls.routes[static_cast<std::size_t> (r.slot)].depth.value()
                            * previous[static_cast<std::size_t> (r.source)];
            if (r.via != 0)
            {
                const double v = previous[static_cast<std::size_t> (r.via)];
                amount *= clampd (r.viaTwoSided ? 0.5 * (v + 1.0) : v, 0.0, 1.0);
            }
            mod[static_cast<std::size_t> (r.dest)] += amount;
            out.route[static_cast<std::size_t> (r.slot)] = static_cast<float> (amount);
        }

    const auto at = [&mod] (ModDest d, int offset = 0) noexcept { return mod[static_cast<std::size_t> (static_cast<int> (d) + offset)]; };
    const auto put = [&out] (ModDest d, int offset, double v) noexcept
    { out.destination[static_cast<std::size_t> (static_cast<int> (d) + offset)] = static_cast<float> (v); };
    for (int o = 0; o < numOscillators; ++o)
    {
        put (ModDest::osc1Pitch, o, ls.value (control::semitones + o) + pitchRangeSemitones * at (ModDest::osc1Pitch, o));
        put (ModDest::osc1Shape, o, clampd (ls.value (control::shape + o) + at (ModDest::osc1Shape, o), 0.0, 1.0));
        put (ModDest::osc1Width, o, clampd (ls.value (control::width + o) + widthRange * at (ModDest::osc1Width, o), 0.05, 0.95));
        put (ModDest::osc1Level, o, clampd (ls.value (control::level + o) + at (ModDest::osc1Level, o), 0.0, 1.0));
        put (ModDest::osc1Position, o, clampd (ls.value (control::position + o) + at (ModDest::osc1Position, o), 0.0, 1.0));
        put (ModDest::osc1Fm, o, clampd (ls.value (control::fmAmount + o) + at (ModDest::osc1Fm, o), 0.0, 1.0));
    }
    put (ModDest::noiseLevel, 0, clampd (ls.value (control::noise) + at (ModDest::noiseLevel), 0.0, 1.0));
    put (ModDest::mixerDrive, 0, clampd (ls.value (control::drive) + at (ModDest::mixerDrive), 0.0, 1.0));

    const double envelope2 = previous[static_cast<int> (ModSource::envelope2)];
    const double keyOctaves = (pitch - 60.0) / 12.0;
    const auto cutoffHz = [&] (int cutoff, int tracking, int amount, ModDest dest) noexcept
    {
        return clampd (std::exp2 (ls.value (cutoff) + ls.value (tracking) * keyOctaves
                                  + octaveRange * (ls.value (amount) * envelope2 + at (dest))), 20.0, 20000.0);
    };
    put (ModDest::svfCutoff, 0, cutoffHz (control::svfCutoff, control::svfKeyTracking, control::svfEnvelope, ModDest::svfCutoff));
    put (ModDest::ladderCutoff, 0, cutoffHz (control::ladderCutoff, control::ladderKeyTracking, control::ladderEnvelope, ModDest::ladderCutoff));
    put (ModDest::svfResonance, 0, clampd (ls.value (control::svfResonance) + at (ModDest::svfResonance), 0.0, 1.0));
    put (ModDest::ladderResonance, 0, clampd (ls.value (control::ladderResonance) + at (ModDest::ladderResonance), 0.0, 1.0));
    put (ModDest::ampLevel, 0, clampd (1.0 + at (ModDest::ampLevel), 0.0, 2.0));
    put (ModDest::pan, 0, clampd (at (ModDest::pan), -1.0, 1.0));
    for (int i = 0; i < numLfos; ++i)
    {
        put (ModDest::lfo1Rate, i, lfoHzNow[static_cast<std::size_t> (i)]);
        out.lfoHz[static_cast<std::size_t> (i)] = static_cast<float> (lfoHzNow[static_cast<std::size_t> (i)]);
        out.source[static_cast<std::size_t> (numEnvelopes + i)]
            = static_cast<float> (previous[static_cast<std::size_t> (static_cast<int> (ModSource::lfo1) + i)]);
    }
    for (int e = 0; e < numEnvelopes; ++e)
        out.source[static_cast<std::size_t> (e)]
            = static_cast<float> (previous[static_cast<std::size_t> (static_cast<int> (ModSource::envelope1) + e)]);
}
} // namespace synth
