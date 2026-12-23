#pragma once
// Seeded random patches for T03, T04 and benchmarks. Extremes are chosen often.
#include "TestUtil.h"

namespace testutil
{
class PatchMaker
{
public:
    explicit PatchMaker (std::uint64_t seed) { random.seed (seed); }

    int pick (int n)             { return static_cast<int> (random.next() % static_cast<std::uint64_t> (n)); }
    bool chance (int percent)    { return pick (100) < percent; }
    float between (float lo, float hi)
    {
        const int kind = pick (10);
        if (kind == 0) return lo;
        if (kind == 1) return hi;
        return lo + static_cast<float> (random.unipolar()) * (hi - lo);
    }
    float value (float lo, float hi, bool allowDamage)
    {
        if (allowDamage && pick (500) == 0)
            return pick (2) == 0 ? std::nanf ("") : HUGE_VALF;
        return between (lo, hi);
    }

    synth::Patch make (bool allowDamage = true)
    {
        using namespace synth;
        Patch p;
        const auto v = [this, allowDamage] (float lo, float hi) { return value (lo, hi, allowDamage); };
        p.voicePool = 8 << pick (3);
        p.bendRange = v (0.0f, 24.0f);
        for (int li = 0; li < numLayers; ++li)
        {
            auto& l = p.layer[static_cast<std::size_t> (li)];
            l.enabled = li == 0 || chance (30);
            for (auto& o : l.osc)
            {
                o.wave = static_cast<Waveform> (pick (numWaveforms));
                o.octave = pick (5) - 2;
                o.semitones = v (-7.0f, 7.0f);
                o.shape = v (0.0f, 1.0f);
                o.width = v (0.05f, 0.95f);
                o.sync = chance (40);
                o.level = v (0.0f, 1.0f);
            }
            l.noiseLevel = v (0.0f, 1.0f);
            l.drive = chance (50) ? 0.0f : v (0.0f, 1.0f);
            for (auto* f : { &l.svf, &l.ladder })
            {
                f->on = chance (75);
                f->cutoffHz = v (20.0f, 20000.0f);
                f->resonance = v (0.0f, 1.0f);
                f->keyTracking = v (0.0f, 2.0f);
                f->envelopeAmount = v (-1.0f, 1.0f);
            }
            l.svfMode = static_cast<SvfMode> (pick (numSvfModes));
            l.parallel = chance (50);
            for (auto& e : l.env)
            {
                e.delay = chance (85) ? 0.0f : v (0.0f, 0.05f);
                e.attack = v (0.001f, 0.05f);
                e.hold = chance (85) ? 0.0f : v (0.0f, 0.05f);
                e.decay = v (0.001f, 0.2f);
                e.sustain = v (0.0f, 1.0f);
                e.release = v (0.001f, 0.2f);
            }
            l.velocitySensitivity = v (0.0f, 1.0f);
            for (auto& f : l.lfo)
            {
                f.wave = static_cast<LfoWave> (pick (numLfoWaves));
                f.rateHz = v (0.01f, 1000.0f);
                f.sync = chance (30);
                f.division = pick (numSyncDivisions);
            }
            const int routes = chance (10) ? numRoutes : pick (12);
            // Without the pad sources of Phase 24, so that the patches, and the figures
            // measured with them, stay the same as before.
            constexpr int earlierSources = numModSources - 2;
            for (int r = 0; r < routes; ++r)
                l.routes[static_cast<std::size_t> (pick (numRoutes))] = {
                    static_cast<ModSource> (pick (earlierSources)), static_cast<ModDest> (pick (numModDests)),
                    chance (25) ? static_cast<ModSource> (pick (earlierSources)) : ModSource::none, v (-1.0f, 1.0f) };
            l.mode = static_cast<VoiceMode> (chance (60) ? 0 : pick (3));
            l.unison = chance (60) ? 1 : 1 + pick (maxUnison);
            l.detuneCents = v (0.0f, 100.0f);
            l.glideSeconds = chance (70) ? 0.0f : v (0.0f, 0.1f);
        }
        return p;
    }

    // Phases 4 to 21: layers, waves, FM, LFO motion, effects, reverb, clock, arpeggiator
    // and sequencer. Separate from make() so that its sequence of patches stays the same.
    void addNewFeatures (synth::Patch& p, bool allowDamage = true)
    {
        using namespace synth;
        const auto v = [this, allowDamage] (float lo, float hi) { return value (lo, hi, allowDamage); };
        static const std::shared_ptr<const WaveTable> wave = []
        {
            WaveData w;
            Random r;
            r.seed (77);
            for (int i = 0; i < 4 * waveFrameSize; ++i)
                w.samples.push_back (static_cast<std::int16_t> (r.bipolar() * 32767.0));
            return WaveTable::build (w);
        }();
        for (auto& l : p.layer)
        {
            for (auto& o : l.osc)
            {
                o.source = static_cast<OscSource> (chance (50) ? 0 : pick (numOscSources));
                o.table = chance (80) ? wave.get() : nullptr;
                o.position = v (0.0f, 1.0f);
                o.fmFrom = chance (60) ? 0 : pick (4);
                o.fmAmount = v (0.0f, 1.0f);
            }
            l.filterFmFrom = chance (70) ? 0 : pick (4);
            l.svf.fmAmount = v (0.0f, 1.0f);
            l.ladder.fmAmount = v (0.0f, 1.0f);
            l.levelDb = v (-60.0f, 6.0f);
            l.pan = v (-1.0f, 1.0f);
            l.mute = chance (10);
            l.solo = chance (10);
            l.keyLow = chance (80) ? 0 : pick (128);
            l.keyHigh = chance (80) ? 127 : pick (128);
            for (auto& f : l.lfo)
            {
                f.variation = chance (60) ? 0.0f : v (0.0f, 1.0f);
                f.delaySeconds = chance (70) ? 0.0f : v (0.0f, 0.05f);
                f.fadeInSeconds = chance (70) ? 0.0f : v (0.0f, 0.05f);
                f.fadeOutSeconds = chance (70) ? 0.0f : v (0.0f, 0.05f);
            }
            auto& x = l.fx;
            x.saturation = static_cast<SaturationType> (chance (60) ? 0 : pick (3));
            x.saturationDrive = v (0.0f, 1.0f);   x.saturationMix = v (0.0f, 1.0f);
            x.lowPassOn = chance (25);            x.lowPassCutoffHz = v (20.0f, 20000.0f);
            x.lowPassResonance = v (0.0f, 1.0f);
            x.ringOn = chance (25);               x.ringHz = v (1.0f, 5000.0f);  x.ringMix = v (0.0f, 1.0f);
            x.phaserOn = chance (25);             x.phaserRateHz = v (0.02f, 10.0f);
            x.phaserDepth = v (0.0f, 1.0f);       x.phaserFeedback = v (-0.9f, 0.9f);  x.phaserMix = v (0.0f, 1.0f);
            x.delayOn = chance (25);              x.delaySync = chance (50);     x.delaySeconds = v (0.001f, 2.0f);
            x.delayFeedback = v (0.0f, 0.95f);    x.delayMix = v (0.0f, 1.0f);   x.delayDivision = pick (numSyncDivisions);
            x.delayLowCutHz = v (minLowCutHz, maxLowCutHz); x.delayHighCutHz = v (minHighCutHz, maxHighCutHz);
            x.delay2On = chance (25);             x.delay2Sync = chance (50);    x.delay2Seconds = v (0.001f, maxDelay2Seconds);
            x.delay2Division = pick (numDelay2Divisions);  x.delay2Feedback = v (0.0f, 0.95f);  x.delay2Mix = v (0.0f, 1.0f);
            x.delay2LowCutHz = v (minLowCutHz, maxLowCutHz); x.delay2HighCutHz = v (minHighCutHz, maxHighCutHz);
            x.delay2PingPong = chance (50);       x.delay2ModDivision = pick (numSyncDivisions);
            x.delay2ModDepth = v (0.0f, 1.0f);    x.delay2Duck = v (0.0f, 1.0f);
            x.chorusOn = chance (25);             x.flanger = chance (50);       x.chorusRateHz = v (0.05f, 5.0f);
            x.chorusDepth = v (0.0f, 1.0f);       x.chorusFeedback = v (-0.9f, 0.9f);  x.chorusMix = v (0.0f, 1.0f);
            auto& a = l.arp;
            a.on = chance (25);                   a.hold = chance (30);          a.mode = static_cast<ArpMode> (pick (numArpModes));
            a.rate = pick (numArpRates);          a.octaves = 1 + pick (4);      a.gate = v (0.05f, 1.0f);
            a.length = 1 + pick (16);
            for (auto& s : a.step)
                s = static_cast<ArpStep> (chance (70) ? 0 : pick (numArpStepKinds));
        }
        p.reverb.on = chance (30);
        p.reverb.type = static_cast<ReverbType> (pick (numReverbTypes));
        p.reverb.decaySeconds = v (0.1f, 30.0f);
        p.reverb.mix = v (0.0f, 1.0f);
        p.clockSource = static_cast<ClockSource> (pick (numClockSources));
        p.internalTempo = v (20.0f, 300.0f);
        auto& q = p.sequencer;
        q.on = chance (20);
        q.mode = static_cast<SequencerMode> (pick (2));
        q.steps = 1 + pick (16);
        q.rate = pick (numArpRates);
        q.gateLength = v (0.05f, 1.0f);
        q.slewSeconds = v (0.0f, 0.2f);
        q.keyTranspose = chance (70);
        for (auto& s : q.step)
        {
            s.transpose = pick (49) - 24;
            s.gate = chance (80);
            s.snapshot = pick (numSnapshots + 1);
        }
        for (auto& s : p.snapshots)
        {
            s.capture (p.layer);
            s.captured = chance (60);
            for (auto& layerValues : s.value)
                for (auto& x : layerValues)
                    if (chance (30))
                        x = v (-1.0f, 2000.0f);
        }
    }

    // One random raw MIDI message.
    void midi (std::uint8_t (&d)[3])
    {
        static const int statuses[] = { 0x90, 0x90, 0x90, 0x90, 0x80, 0x80, 0xB0, 0xD0, 0xA0, 0xE0 };
        static const int controllers[] = { 1, 64, 64, 120, 121, 123 };
        const int status = statuses[pick (10)];
        d[0] = static_cast<std::uint8_t> (status | pick (16));
        d[1] = static_cast<std::uint8_t> (status == 0xB0 ? controllers[pick (6)] : (chance (80) ? 36 + pick (60) : pick (128)));
        d[2] = static_cast<std::uint8_t> (pick (128));
    }

    synth::Random random;
};
} // namespace testutil
