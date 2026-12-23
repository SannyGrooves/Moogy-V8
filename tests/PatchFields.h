#pragma once
// Every field of a patch as named numbers, written out by hand so that tests can say which
// fields a change touched without using the code under test.
#include "synth/Patch.h"

#include <map>
#include <string>

namespace testutil
{
inline std::map<std::string, double> flatten (const synth::Patch& p)
{
    std::map<std::string, double> m;
    m["pool"] = p.voicePool;
    m["bend"] = p.bendRange;
    m["output"] = p.outputLevelDb;
    m["clock"] = static_cast<int> (p.clockSource);
    m["tempo"] = p.internalTempo;
    m["reverb.on"] = p.reverb.on;
    m["reverb.type"] = static_cast<int> (p.reverb.type);
    m["reverb.decay"] = p.reverb.decaySeconds;
    m["reverb.mix"] = p.reverb.mix;
    m["reverb.lowcut"] = p.reverb.lowCutHz;
    m["reverb.highcut"] = p.reverb.highCutHz;
    m["reverb.engine"] = p.reverb.impulse;
    m["reverb.ir"] = p.reverb.impulseIndex;
    m["seq.on"] = p.sequencer.on;
    m["seq.mode"] = static_cast<int> (p.sequencer.mode);
    m["seq.steps"] = p.sequencer.steps;
    m["seq.rate"] = p.sequencer.rate;
    m["seq.gate"] = p.sequencer.gateLength;
    m["seq.slew"] = p.sequencer.slewSeconds;
    m["seq.keytranspose"] = p.sequencer.keyTranspose;
    m["pad.x"] = p.padX;
    m["pad.y"] = p.padY;
    m["mb.on"] = p.multiband.on;
    m["mb.auto"] = p.multiband.automatic;
    m["mb.threshold"] = p.multiband.thresholdDb;
    m["mb.ratio"] = p.multiband.ratio;
    m["mb.knee"] = p.multiband.kneeDb;
    m["mb.attack"] = p.multiband.attackMs;
    m["mb.release"] = p.multiband.releaseMs;
    m["mb.mix"] = p.multiband.mix;
    m["mb.bass"] = p.multiband.bassOptimize;
    m["mb.warmth"] = p.multiband.warmth;
    for (std::size_t i = 0; i < p.multiband.bandGainDb.size(); ++i)
        m["mb.band" + std::to_string (i + 1)] = p.multiband.bandGainDb[i];
    for (std::size_t i = 0; i < p.sequencer.step.size(); ++i)
    {
        const std::string k = "seq.step" + std::to_string (i + 1) + ".";
        m[k + "transpose"] = p.sequencer.step[i].transpose;
        m[k + "gate"] = p.sequencer.step[i].gate;
        m[k + "snapshot"] = p.sequencer.step[i].snapshot;
    }
    for (std::size_t li = 0; li < p.layer.size(); ++li)
    {
        const auto& l = p.layer[li];
        const std::string at = "layer" + std::to_string (li + 1) + ".";
        m[at + "enabled"] = l.enabled;
        for (std::size_t o = 0; o < l.osc.size(); ++o)
        {
            const std::string k = at + "osc" + std::to_string (o + 1) + ".";
            const auto& s = l.osc[o];
            m[k + "wave"] = static_cast<int> (s.wave);
            m[k + "octave"] = s.octave;
            m[k + "freq"] = s.semitones;
            m[k + "shape"] = s.shape;
            m[k + "width"] = s.width;
            m[k + "sync"] = s.sync;
            m[k + "level"] = s.level;
            m[k + "type"] = static_cast<int> (s.source);
            m[k + "position"] = s.position;
            m[k + "fm_from"] = s.fmFrom;
            m[k + "fm"] = s.fmAmount;
        }
        m[at + "filterfmfrom"] = l.filterFmFrom;
        m[at + "level"] = l.levelDb;
        m[at + "pan"] = l.pan;
        m[at + "mute"] = l.mute;
        m[at + "solo"] = l.solo;
        m[at + "keylow"] = l.keyLow;
        m[at + "keyhigh"] = l.keyHigh;
        const auto& x = l.fx;
        const std::pair<const char*, double> effects[] = {
            { "sat.type", static_cast<int> (x.saturation) }, { "sat.drive", x.saturationDrive }, { "sat.mix", x.saturationMix },
            { "fxlp.on", x.lowPassOn }, { "fxlp.cutoff", x.lowPassCutoffHz }, { "fxlp.res", x.lowPassResonance },
            { "ring.on", x.ringOn }, { "ring.freq", x.ringHz }, { "ring.mix", x.ringMix },
            { "phaser.on", x.phaserOn }, { "phaser.rate", x.phaserRateHz }, { "phaser.depth", x.phaserDepth },
            { "phaser.feedback", x.phaserFeedback }, { "phaser.mix", x.phaserMix },
            { "delay.on", x.delayOn }, { "delay.sync", x.delaySync }, { "delay.time", x.delaySeconds },
            { "delay.feedback", x.delayFeedback }, { "delay.mix", x.delayMix }, { "delay.division", x.delayDivision },
            { "delay.lowcut", x.delayLowCutHz }, { "delay.highcut", x.delayHighCutHz },
            { "delay2.on", x.delay2On }, { "delay2.sync", x.delay2Sync }, { "delay2.division", x.delay2Division },
            { "delay2.time", x.delay2Seconds }, { "delay2.feedback", x.delay2Feedback }, { "delay2.mix", x.delay2Mix },
            { "delay2.lowcut", x.delay2LowCutHz }, { "delay2.highcut", x.delay2HighCutHz },
            { "delay2.pingpong", x.delay2PingPong }, { "delay2.mod_rate", x.delay2ModDivision },
            { "delay2.mod_depth", x.delay2ModDepth }, { "delay2.duck", x.delay2Duck },
            { "chorus.on", x.chorusOn }, { "chorus.mode", x.flanger }, { "chorus.rate", x.chorusRateHz },
            { "chorus.depth", x.chorusDepth }, { "chorus.feedback", x.chorusFeedback }, { "chorus.mix", x.chorusMix },
            { "arp.on", l.arp.on }, { "arp.mode", static_cast<int> (l.arp.mode) }, { "arp.rate", l.arp.rate },
            { "arp.octaves", l.arp.octaves }, { "arp.gate", l.arp.gate }, { "arp.hold", l.arp.hold },
            { "arp.length", l.arp.length },
            { "tube.type", x.tubeType }, { "tube.saturation", x.tubeSaturation }, { "tube.warmth", x.tubeWarmth },
            { "tube.colour", x.tubeColour } };
        for (const auto& [name, value] : effects)
            m[at + name] = value;
        for (std::size_t i = 0; i < l.arp.step.size(); ++i)
            m[at + "arp.step" + std::to_string (i + 1)] = static_cast<int> (l.arp.step[i]);
        m[at + "noise"] = l.noiseLevel;
        m[at + "drive"] = l.drive;
        const synth::FilterSettings* filters[] = { &l.svf, &l.ladder };
        for (int f = 0; f < 2; ++f)
        {
            const std::string k = at + (f == 0 ? "svf." : "ladder.");
            m[k + "on"] = filters[f]->on;
            m[k + "cutoff"] = filters[f]->cutoffHz;
            m[k + "res"] = filters[f]->resonance;
            m[k + "keytrack"] = filters[f]->keyTracking;
            m[k + "env2"] = filters[f]->envelopeAmount;
            m[k + "fm"] = filters[f]->fmAmount;
        }
        m[at + "svfmode"] = static_cast<int> (l.svfMode);
        m[at + "parallel"] = l.parallel;
        for (std::size_t e = 0; e < l.env.size(); ++e)
        {
            const std::string k = at + "env" + std::to_string (e + 1) + ".";
            m[k + "delay"] = l.env[e].delay;
            m[k + "attack"] = l.env[e].attack;
            m[k + "hold"] = l.env[e].hold;
            m[k + "decay"] = l.env[e].decay;
            m[k + "sustain"] = l.env[e].sustain;
            m[k + "release"] = l.env[e].release;
        }
        m[at + "velocity"] = l.velocitySensitivity;
        for (std::size_t i = 0; i < l.lfo.size(); ++i)
        {
            const std::string k = at + "lfo" + std::to_string (i + 1) + ".";
            m[k + "wave"] = static_cast<int> (l.lfo[i].wave);
            m[k + "rate"] = l.lfo[i].rateHz;
            m[k + "sync"] = l.lfo[i].sync;
            m[k + "division"] = l.lfo[i].division;
            m[k + "variation"] = l.lfo[i].variation;
            m[k + "delay"] = l.lfo[i].delaySeconds;
            m[k + "fade_in"] = l.lfo[i].fadeInSeconds;
            m[k + "fade_out"] = l.lfo[i].fadeOutSeconds;
        }
        for (std::size_t r = 0; r < l.routes.size(); ++r)
        {
            const std::string k = at + "route" + std::to_string (r + 1) + ".";
            m[k + "source"] = static_cast<int> (l.routes[r].source);
            m[k + "dest"] = static_cast<int> (l.routes[r].dest);
            m[k + "via"] = static_cast<int> (l.routes[r].via);
            m[k + "depth"] = l.routes[r].depth;
        }
        m[at + "mode"] = static_cast<int> (l.mode);
        m[at + "unison"] = l.unison;
        m[at + "detune"] = l.detuneCents;
        m[at + "glide"] = l.glideSeconds;
    }
    return m;
}

// The one patch field each parameter ID is allowed to change, worked out from the ID text.
inline std::string expectedField (const std::string& id)
{
    if (id == "global_xy_x") return "pad.x";
    if (id == "global_xy_y") return "pad.y";
    if (id == "global_bend_range") return "bend";
    if (id == "global_output_level") return "output";
    if (id == "global_clock_source") return "clock";
    if (id == "global_tempo") return "tempo";
    if (id.rfind ("global_mb_band", 0) == 0) return "mb.band" + std::to_string (std::stoi (id.substr (14, 2)));
    if (id == "global_mb_mode") return "mb.auto";
    if (id.rfind ("global_mb_", 0) == 0) return "mb." + id.substr (10);
    if (id.rfind ("global_reverb_", 0) == 0) return "reverb." + id.substr (14);
    if (id.rfind ("global_seq_step", 0) == 0 && id != "global_seq_steps")
        return "seq.step" + std::to_string (std::stoi (id.substr (15, 2))) + "." + id.substr (18);
    if (id.rfind ("global_seq_", 0) == 0)
    {
        const std::string tail = id.substr (11);
        return "seq." + (tail == "key_transpose" ? std::string ("keytranspose") : tail);
    }
    const std::string rest = id.substr (3);                 // after "l1_", "l2_" or "l3_"
    const auto cut = rest.find ('_');
    const std::string head = rest.substr (0, cut), tail = cut == std::string::npos ? "" : rest.substr (cut + 1);
    const std::string at = "layer" + id.substr (1, 1) + ".";
    if (rest == "on") return at + "enabled";
    if (rest == "key_low") return at + "keylow";
    if (rest == "key_high") return at + "keyhigh";
    if (rest == "filter_fm_from") return at + "filterfmfrom";
    if (head.rfind ("osc", 0) == 0 || head.rfind ("env", 0) == 0 || head.rfind ("lfo", 0) == 0)
        return at + head + "." + tail;
    if (head.rfind ("route", 0) == 0)
        return at + "route" + std::to_string (std::stoi (head.substr (5))) + ".depth";
    if (head == "svf" && tail == "mode") return at + "svfmode";
    if (head == "svf" || head == "ladder") return at + head + "." + tail;
    for (const char* effect : { "sat", "fxlp", "ring", "phaser", "delay", "delay2", "chorus", "tube" })
        if (head == effect)
            return at + head + "." + tail;
    if (head == "arp")
        return tail.rfind ("step", 0) == 0 ? at + "arp.step" + std::to_string (std::stoi (tail.substr (4)))
                                           : at + "arp." + tail;
    if (rest == "noise_level") return at + "noise";
    if (rest == "mix_drive") return at + "drive";
    if (rest == "filter_routing") return at + "parallel";
    if (rest == "velocity_sens") return at + "velocity";
    if (rest == "voice_mode") return at + "mode";
    return at + rest;                                       // unison, detune, glide, level, pan, mute, solo
}
} // namespace testutil
