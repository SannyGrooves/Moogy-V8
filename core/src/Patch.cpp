#include "synth/Patch.h"
#include "synth/Tube.h"                  // numTubeVoicings

#include <cstring>

namespace synth
{
namespace
{
    void fix (float& v, float lo, float hi, float fallback) noexcept
    {
        v = std::isfinite (v) ? clampf (v, lo, hi) : fallback;
    }
    void fixInt (int& v, int lo, int hi) noexcept { v = v < lo ? lo : (v > hi ? hi : v); }

    template <typename Enum>
    void fixEnum (Enum& v, int count, Enum fallback) noexcept
    {
        const int i = static_cast<int> (v);
        if (i < 0 || i >= count)
            v = fallback;
    }

    // A bool copied from damaged data may hold any byte. Normalise it without reading it as bool.
    void fixBool (bool& b) noexcept
    {
        unsigned char raw = 0;
        std::memcpy (&raw, &b, 1);
        b = raw != 0;
    }

    void fixFilter (FilterSettings& f) noexcept
    {
        fixBool (f.on);
        fix (f.cutoffHz, 20.0f, 20000.0f, 20000.0f);
        fix (f.resonance, 0.0f, 1.0f, 0.0f);
        fix (f.keyTracking, 0.0f, 2.0f, 0.0f);
        fix (f.envelopeAmount, -1.0f, 1.0f, 0.0f);
    }
}

namespace
{
    // The one list of what a snapshot holds. Order is saved: add at the end only.
    template <typename Layer, typename F>
    void forEachSnapshotValue (Layer& l, F&& f) noexcept
    {
        int i = 0;
        for (auto& o : l.osc)
        {
            f (i++, o.shape); f (i++, o.width); f (i++, o.level); f (i++, o.position); f (i++, o.fmAmount);
        }
        f (i++, l.noiseLevel);
        f (i++, l.drive);
        f (i++, l.svf.cutoffHz);    f (i++, l.svf.resonance);
        f (i++, l.ladder.cutoffHz); f (i++, l.ladder.resonance);
        f (i++, l.levelDb);         f (i++, l.pan);
        static_assert (5 * numOscillators + 8 == numSnapshotValues, "update numSnapshotValues");
    }
}

void Snapshot::capture (const std::array<LayerSettings, numLayers>& layers) noexcept
{
    captured = true;
    for (std::size_t l = 0; l < numLayers; ++l)
        forEachSnapshotValue (layers[l], [this, l] (int i, const float& v) { value[l][static_cast<std::size_t> (i)] = v; });
}

void Snapshot::restore (const std::array<float, numSnapshotValues>& from, LayerSettings& layer) noexcept
{
    forEachSnapshotValue (layer, [&from] (int i, float& v) { v = from[static_cast<std::size_t> (i)]; });
}

void Patch::sanitise() noexcept
{
    fixBool (reverb.on);
    fixEnum (reverb.type, numReverbTypes, ReverbType::room);
    fix (reverb.decaySeconds, 0.1f, 30.0f, 2.0f);
    fix (reverb.mix, 0.0f, 1.0f, 0.2f);
    fix (reverb.lowCutHz, minLowCutHz, maxLowCutHz, minLowCutHz);
    fix (reverb.highCutHz, minHighCutHz, maxHighCutHz, maxHighCutHz);
    fixBool (reverb.impulse);
    fixInt (reverb.impulseIndex, 0, numImpulses - 1);
    fixEnum (clockSource, numClockSources, ClockSource::host);
    fix (internalTempo, 20.0f, 300.0f, 120.0f);
    fixBool (sequencer.on);
    fixEnum (sequencer.mode, 2, SequencerMode::notes);
    fixInt (sequencer.steps, 1, numSequencerSteps);
    fixInt (sequencer.rate, 0, numArpRates - 1);
    fix (sequencer.gateLength, 0.05f, 1.0f, 0.5f);
    fix (sequencer.slewSeconds, 0.0f, 2.0f, 0.05f);
    fixBool (sequencer.keyTranspose);
    for (auto& s : sequencer.step)
    {
        fixInt (s.transpose, -24, 24);
        fixBool (s.gate);
        fixInt (s.snapshot, 0, numSnapshots);
    }
    for (auto& s : snapshots)
    {
        fixBool (s.captured);
        for (auto& layerValues : s.value)
            for (auto& v : layerValues)
                if (! std::isfinite (v))
                    v = 0.0f;                        // restore() results are limited below
    }

    voicePool = voicePool <= 8 ? 8 : (voicePool <= 16 ? 16 : 32);
    fix (bendRange, 0.0f, 24.0f, 2.0f);
    fix (padX, -1.0f, 1.0f, 0.0f);
    fix (padY, -1.0f, 1.0f, 0.0f);
    fix (outputLevelDb, -60.0f, 6.0f, 0.0f);
    {
        using M = MultibandSettings;
        auto& m = multiband;
        fixBool (m.on);
        fixBool (m.automatic);
        fix (m.thresholdDb, M::minThresholdDb, M::maxThresholdDb, M::defaultThresholdDb);
        fix (m.ratio, M::minRatio, M::maxRatio, M::defaultRatio);
        fix (m.kneeDb, M::minKneeDb, M::maxKneeDb, M::defaultKneeDb);
        fix (m.attackMs, M::minAttackMs, M::maxAttackMs, M::defaultAttackMs);
        fix (m.releaseMs, M::minReleaseMs, M::maxReleaseMs, M::defaultReleaseMs);
        fix (m.mix, 0.0f, 1.0f, M::defaultMix);
        fix (m.bassOptimize, 0.0f, 1.0f, M::defaultBassOptimize);
        fix (m.warmth, 0.0f, 1.0f, M::defaultWarmth);
        for (auto& g : m.bandGainDb)
            fix (g, M::minBandGainDb, M::maxBandGainDb, 0.0f);
    }

    for (auto& l : layer)
    {
        fixBool (l.enabled);
        for (auto& o : l.osc)
        {
            fixEnum (o.source, numOscSources, OscSource::analog);
            fix (o.position, 0.0f, 1.0f, 0.0f);
            fixInt (o.fmFrom, 0, numOscillators);
            fix (o.fmAmount, 0.0f, 1.0f, 0.0f);
            fixEnum (o.wave, numWaveforms, Waveform::saw);
            fixInt (o.octave, -2, 2);
            fix (o.semitones, -7.0f, 7.0f, 0.0f);
            fix (o.shape, 0.0f, 1.0f, 0.0f);
            fix (o.width, 0.05f, 0.95f, 0.5f);
            fixBool (o.sync);
            fix (o.level, 0.0f, 1.0f, 0.0f);
        }
        l.osc[0].sync = false;                       // oscillator 1 is the sync master
        for (int o = 0; o < numOscillators; ++o)     // an oscillator cannot modulate itself
            if (l.osc[static_cast<std::size_t> (o)].fmFrom == o + 1)
                l.osc[static_cast<std::size_t> (o)].fmFrom = 0;
        fixInt (l.filterFmFrom, 0, numOscillators);
        fix (l.svf.fmAmount, 0.0f, 1.0f, 0.0f);
        fix (l.ladder.fmAmount, 0.0f, 1.0f, 0.0f);
        fix (l.levelDb, -60.0f, 6.0f, 0.0f);
        fix (l.pan, -1.0f, 1.0f, 0.0f);
        fixBool (l.mute);
        fixBool (l.solo);
        fixInt (l.keyLow, 0, 127);
        fixInt (l.keyHigh, 0, 127);
        auto& x = l.fx;
        fixEnum (x.saturation, numSaturationTypes, SaturationType::off);
        fix (x.saturationDrive, 0.0f, 1.0f, 0.3f);
        fix (x.saturationMix, 0.0f, 1.0f, 1.0f);
        fixBool (x.lowPassOn);
        fix (x.lowPassCutoffHz, 20.0f, 20000.0f, 20000.0f);
        fix (x.lowPassResonance, 0.0f, 1.0f, 0.0f);
        fixBool (x.ringOn);
        fix (x.ringHz, 1.0f, 5000.0f, 200.0f);
        fix (x.ringMix, 0.0f, 1.0f, 0.5f);
        fixBool (x.phaserOn);
        fix (x.phaserRateHz, 0.02f, 10.0f, 0.5f);
        fix (x.phaserDepth, 0.0f, 1.0f, 0.5f);
        fix (x.phaserFeedback, -0.9f, 0.9f, 0.3f);
        fix (x.phaserMix, 0.0f, 1.0f, 0.5f);
        fixBool (x.delayOn);
        fixBool (x.delaySync);
        fix (x.delaySeconds, 0.001f, 2.0f, 0.375f);
        fix (x.delayFeedback, 0.0f, 0.95f, 0.3f);
        fix (x.delayMix, 0.0f, 1.0f, 0.25f);
        fixInt (x.delayDivision, 0, numSyncDivisions - 1);
        fix (x.delayLowCutHz, minLowCutHz, maxLowCutHz, minLowCutHz);
        fix (x.delayHighCutHz, minHighCutHz, maxHighCutHz, maxHighCutHz);
        fixBool (x.delay2On);
        fixBool (x.delay2Sync);
        fixBool (x.delay2PingPong);
        fixInt (x.delay2Division, 0, numDelay2Divisions - 1);
        fix (x.delay2Seconds, 0.001f, maxDelay2Seconds, 0.3f);
        fix (x.delay2Feedback, 0.0f, 0.95f, 0.35f);
        fix (x.delay2Mix, 0.0f, 1.0f, 0.25f);
        fix (x.delay2LowCutHz, minLowCutHz, maxLowCutHz, minLowCutHz);
        fix (x.delay2HighCutHz, minHighCutHz, maxHighCutHz, maxHighCutHz);
        fixInt (x.delay2ModDivision, 0, numSyncDivisions - 1);
        fix (x.delay2ModDepth, 0.0f, 1.0f, 0.0f);
        fix (x.delay2Duck, 0.0f, 1.0f, 0.0f);
        fixBool (x.chorusOn);
        fixBool (x.flanger);
        fix (x.chorusRateHz, 0.05f, 5.0f, 0.8f);
        fix (x.chorusDepth, 0.0f, 1.0f, 0.5f);
        fix (x.chorusFeedback, -0.9f, 0.9f, 0.0f);
        fix (x.chorusMix, 0.0f, 1.0f, 0.5f);
        fixInt (x.tubeType, 0, numTubeVoicings);
        fix (x.tubeSaturation, 0.0f, 2.0f, 1.0f);
        fix (x.tubeWarmth, 0.0f, 1.0f, 0.0f);
        fix (x.tubeColour, -1.0f, 1.0f, 0.0f);
        auto& a = l.arp;
        fixBool (a.on);
        fixBool (a.hold);
        fixEnum (a.mode, numArpModes, ArpMode::up);
        fixInt (a.rate, 0, numArpRates - 1);
        fixInt (a.octaves, 1, maxArpOctaves);
        fix (a.gate, 0.05f, 1.0f, 0.5f);
        fixInt (a.length, 1, numArpSteps);
        for (auto& s : a.step)
            fixEnum (s, numArpStepKinds, ArpStep::play);
        fix (l.noiseLevel, 0.0f, 1.0f, 0.0f);
        fix (l.drive, 0.0f, 1.0f, 0.0f);
        fixFilter (l.svf);
        fixFilter (l.ladder);
        fixEnum (l.svfMode, numSvfModes, SvfMode::lowPass);
        fixBool (l.parallel);
        for (auto& e : l.env)
        {
            fix (e.delay, 0.0f, 20.0f, 0.0f);
            fix (e.attack, 0.001f, 20.0f, 0.005f);
            fix (e.hold, 0.0f, 20.0f, 0.0f);
            fix (e.decay, 0.001f, 20.0f, 0.3f);
            fix (e.sustain, 0.0f, 1.0f, 0.7f);
            fix (e.release, 0.001f, 20.0f, 0.2f);
        }
        fix (l.velocitySensitivity, 0.0f, 1.0f, 0.5f);
        for (auto& f : l.lfo)
        {
            fixEnum (f.wave, numLfoWaves, LfoWave::sine);
            fix (f.rateHz, static_cast<float> (minLfoHz), static_cast<float> (maxLfoHz), 2.0f);
            fix (f.variation, 0.0f, 1.0f, 0.0f);
            fix (f.delaySeconds, 0.0f, 10.0f, 0.0f);
            fix (f.fadeInSeconds, 0.0f, 10.0f, 0.0f);
            fix (f.fadeOutSeconds, 0.0f, 10.0f, 0.0f);
            fixBool (f.sync);
            fixInt (f.division, 0, numSyncDivisions - 1);
        }
        for (auto& r : l.routes)
        {
            fixEnum (r.source, numModSources, ModSource::none);
            fixEnum (r.dest, numModDests, ModDest::none);
            fixEnum (r.via, numModSources, ModSource::none);
            fix (r.depth, -1.0f, 1.0f, 0.0f);
        }
        fixEnum (l.mode, 3, VoiceMode::poly);
        fixInt (l.unison, 1, maxUnison);
        fix (l.detuneCents, 0.0f, 100.0f, 10.0f);
        fix (l.glideSeconds, 0.0f, 10.0f, 0.0f);
    }
}
} // namespace synth
