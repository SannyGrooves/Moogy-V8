// Original recipes made for this synth (D003). Every number here is a guess and none of
// these sounds has been listened to. Shared choice numbers:
//   waves 0 triangle, 1 saw, 2 pulse     octave 0..4 = 32' 16' 8' 4' 2'
//   voice mode 0 poly, 1 mono, 2 legato  chorus mode 0 chorus, 1 flanger
//   reverb 0 room, 1 hall, 2 plate, 3 shimmer, 4 space
#include "synth/Factory.h"

namespace synth::factory
{
namespace
{
    using S = ModSource;
    using D = ModDest;
}

const std::vector<Recipe>& starters()
{
    static const std::vector<Recipe> list = {
        { "s-pluck", "Pluck starter", Kind::pluck, "pluck,starter",
          "One saw through the ladder filter; envelope 2 closes it quickly.",
          { { "l1_osc1_level", 100.0f }, { "l1_env1_decay", 0.6f }, { "l1_env1_sustain", 0.0f }, { "l1_env1_release", 0.25f },
            { "l1_env2_decay", 0.4f }, { "l1_env2_sustain", 0.0f }, { "l1_env2_release", 0.2f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 650.0f }, { "l1_ladder_env2", 70.0f },
            { "l1_ladder_res", 20.0f }, { "l1_ladder_keytrack", 50.0f } },
          {} },
        { "s-pad", "Pad starter", Kind::pad, "pad,starter",
          "Two detuned saws with a slow attack and a long release.",
          { { "l1_osc2_level", 60.0f }, { "l1_osc2_freq", 0.12f }, { "l1_osc1_level", 60.0f },
            { "l1_env1_attack", 0.9f }, { "l1_env1_decay", 1.0f }, { "l1_env1_sustain", 85.0f }, { "l1_env1_release", 1.8f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 2200.0f }, { "l1_ladder_keytrack", 40.0f } },
          {} },
        { "s-lead", "Lead starter", Kind::lead, "lead,starter",
          "One voice at a time: saw and pulse with a short glide.",
          { { "l1_voice_mode", 2 }, { "l1_glide", 0.06f }, { "l1_osc1_level", 65.0f },
            { "l1_osc2_wave", 2 }, { "l1_osc2_level", 45.0f }, { "l1_osc2_freq", 0.08f },
            { "l1_env1_sustain", 85.0f }, { "l1_env1_release", 0.15f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 4200.0f }, { "l1_ladder_res", 15.0f },
            { "l1_ladder_keytrack", 60.0f } },
          {} },
        { "s-bass", "Bass starter", Kind::bass, "bass,starter",
          "One voice: saw with a pulse an octave lower and a low ladder filter.",
          { { "l1_voice_mode", 1 }, { "l1_osc1_level", 65.0f },
            { "l1_osc2_wave", 2 }, { "l1_osc2_octave", 1 }, { "l1_osc2_level", 55.0f },
            { "l1_env1_decay", 0.4f }, { "l1_env1_sustain", 75.0f }, { "l1_env1_release", 0.1f },
            { "l1_env2_decay", 0.25f }, { "l1_env2_sustain", 20.0f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 230.0f }, { "l1_ladder_env2", 35.0f },
            { "l1_ladder_res", 15.0f }, { "l1_ladder_keytrack", 30.0f } },
          {} },
        { "s-brass", "Brass starter", Kind::brass, "brass,starter",
          "Two saws whose filter opens as the note starts.",
          { { "l1_osc1_level", 60.0f }, { "l1_osc2_level", 55.0f }, { "l1_osc2_freq", 0.07f },
            { "l1_env1_attack", 0.07f }, { "l1_env1_sustain", 85.0f }, { "l1_env1_release", 0.18f },
            { "l1_env2_attack", 0.11f }, { "l1_env2_decay", 0.5f }, { "l1_env2_sustain", 60.0f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 650.0f }, { "l1_ladder_env2", 45.0f },
            { "l1_ladder_keytrack", 50.0f } },
          {} },
        { "s-keys", "Keys starter", Kind::keys, "keys,starter",
          "Triangle and pulse that start at once and slowly fade while held.",
          { { "l1_osc1_wave", 0 }, { "l1_osc1_level", 75.0f }, { "l1_osc2_wave", 2 }, { "l1_osc2_width", 30.0f },
            { "l1_osc2_level", 25.0f },
            { "l1_env1_attack", 0.002f }, { "l1_env1_decay", 2.6f }, { "l1_env1_sustain", 15.0f }, { "l1_env1_release", 0.3f },
            { "l1_env2_decay", 0.8f }, { "l1_env2_sustain", 20.0f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 1800.0f }, { "l1_ladder_env2", 30.0f },
            { "l1_ladder_keytrack", 60.0f }, { "l1_velocity_sens", 70.0f } },
          {} },
    };
    return list;
}

const std::vector<Recipe>& sounds()
{
    static const std::vector<Recipe> list = {
        { "f-pluck-1", "Pebble Step", Kind::pluck, "pluck,bright,delay",
          "Pulse and saw plucked through the ladder filter, with a synced delay. The delay adds an echo tail.",
          { { "l1_osc1_wave", 2 }, { "l1_osc1_width", 35.0f }, { "l1_osc1_level", 85.0f }, { "l1_osc2_level", 65.0f },
            { "l1_osc2_freq", 0.06f },
            { "l1_env1_decay", 0.5f }, { "l1_env1_sustain", 0.0f }, { "l1_env1_release", 0.3f },
            { "l1_env2_decay", 0.3f }, { "l1_env2_sustain", 0.0f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 950.0f }, { "l1_ladder_env2", 65.0f }, { "l1_ladder_res", 30.0f },
            { "l1_ladder_keytrack", 60.0f },
            { "l1_delay_on", 1 }, { "l1_delay_sync", 1 }, { "l1_delay_division", 12 }, { "l1_delay_feedback", 28.0f },
            { "l1_delay_mix", 20.0f } },
          {} },
        { "f-pluck-2", "Wire Garden", Kind::pluck, "pluck,soft,wide",
          "Two triangles a fifth apart with a short filter sweep and a room reverb.",
          { { "l1_osc1_wave", 0 }, { "l1_osc1_level", 70.0f }, { "l1_osc2_wave", 0 }, { "l1_osc2_freq", 7.0f },
            { "l1_osc2_level", 25.0f }, { "l1_noise_level", 3.0f }, { "l1_mix_drive", 15.0f },
            { "l1_env1_decay", 0.55f }, { "l1_env1_sustain", 0.0f }, { "l1_env1_release", 0.5f },
            { "l1_env2_decay", 0.12f }, { "l1_env2_sustain", 0.0f },
            { "l1_svf_cutoff", 1200.0f }, { "l1_svf_env2", 45.0f }, { "l1_ladder_on", 0 }, { "l1_svf_keytrack", 80.0f },
            { "global_reverb_on", 1 }, { "global_reverb_type", 0 }, { "global_reverb_decay", 1.1f },
            { "global_reverb_mix", 22.0f } },
          {} },
        { "f-pad-1", "Slow Harbour", Kind::pad, "pad,warm,chorus",
          "Three detuned saws, two-voice unison, chorus and a hall reverb. The heaviest factory sound: each key uses two voices.",
          { { "l1_osc1_level", 45.0f }, { "l1_osc2_level", 45.0f }, { "l1_osc2_freq", 0.14f },
            { "l1_osc3_level", 35.0f }, { "l1_osc3_octave", 1 }, { "l1_osc3_freq", -0.09f },
            { "l1_unison", 2 }, { "l1_detune", 9.0f },
            { "l1_env1_attack", 1.2f }, { "l1_env1_sustain", 90.0f }, { "l1_env1_release", 2.4f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 1500.0f }, { "l1_ladder_keytrack", 40.0f },
            { "l1_lfo1_rate", 0.18f },
            { "l1_chorus_on", 1 }, { "l1_chorus_rate", 0.4f }, { "l1_chorus_depth", 40.0f }, { "l1_chorus_mix", 40.0f },
            { "global_reverb_on", 1 }, { "global_reverb_type", 1 }, { "global_reverb_decay", 3.5f },
            { "global_reverb_mix", 25.0f } },
          { { 0, S::lfo1, D::ladderCutoff, 8.0f } } },
        { "f-pad-2", "Frost Canopy", Kind::pad, "pad,airy,motion",
          "Two pulses whose widths drift, with a little noise and a long plate reverb.",
          { { "l1_osc1_wave", 2 }, { "l1_osc1_level", 45.0f }, { "l1_osc2_wave", 2 }, { "l1_osc2_level", 40.0f },
            { "l1_osc2_octave", 3 }, { "l1_osc2_freq", 0.1f }, { "l1_noise_level", 2.0f },
            { "l1_env1_attack", 0.7f }, { "l1_env1_sustain", 85.0f }, { "l1_env1_release", 2.2f },
            { "l1_svf_cutoff", 3200.0f }, { "l1_ladder_on", 0 }, { "l1_svf_res", 10.0f },
            { "l1_lfo1_rate", 0.27f }, { "l1_lfo2_rate", 0.19f }, { "l1_lfo1_wave", 1 }, { "l1_lfo2_wave", 1 },
            { "global_reverb_on", 1 }, { "global_reverb_type", 2 }, { "global_reverb_decay", 3.0f },
            { "global_reverb_mix", 28.0f } },
          { { 0, S::lfo1, D::osc1Width, 45.0f }, { 0, S::lfo2, D::osc2Width, -40.0f } } },
        { "f-lead-1", "Bright Courier", Kind::lead, "lead,mono,glide",
          "Synced second oscillator, glide, vibrato from the mod wheel and a short delay.",
          { { "l1_voice_mode", 2 }, { "l1_glide", 0.08f }, { "l1_osc1_level", 40.0f },
            { "l1_osc2_level", 65.0f }, { "l1_osc2_sync", 1 }, { "l1_osc2_freq", 7.0f },
            { "l1_env1_sustain", 85.0f }, { "l1_env1_release", 0.18f },
            { "l1_env2_decay", 0.6f }, { "l1_env2_sustain", 35.0f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 3000.0f }, { "l1_ladder_env2", 20.0f }, { "l1_ladder_res", 20.0f },
            { "l1_ladder_keytrack", 60.0f }, { "l1_lfo1_rate", 5.4f },
            { "l1_delay_on", 1 }, { "l1_delay_time", 0.29f }, { "l1_delay_feedback", 25.0f }, { "l1_delay_mix", 16.0f } },
          { { 0, S::lfo1, D::osc1Pitch, 2.0f, S::modWheel }, { 0, S::lfo1, D::osc2Pitch, 2.0f, S::modWheel } } },
        { "f-lead-2", "Signal Flare", Kind::lead, "lead,mono,thick",
          "Four-voice unison saw and pulse through both filters in series, with a little valve saturation.",
          { { "l1_voice_mode", 1 }, { "l1_unison", 4 }, { "l1_detune", 14.0f }, { "l1_osc1_level", 45.0f },
            { "l1_osc2_wave", 2 }, { "l1_osc2_level", 35.0f }, { "l1_osc2_octave", 1 }, { "l1_glide", 0.03f },
            { "l1_env1_sustain", 90.0f }, { "l1_env1_release", 0.2f },
            { "l1_svf_cutoff", 9000.0f }, { "l1_ladder_cutoff", 3600.0f }, { "l1_ladder_res", 10.0f },
            { "l1_ladder_keytrack", 50.0f },
            { "l1_sat_type", 1 }, { "l1_sat_drive", 25.0f }, { "l1_sat_mix", 60.0f } },
          { { 0, S::modWheel, D::ladderCutoff, 25.0f } } },
        { "f-bass-1", "Deep Anchor", Kind::bass, "bass,sub,round",
          "A triangle an octave down under a soft saw, with a low ladder filter.",
          { { "l1_voice_mode", 1 }, { "l1_osc1_wave", 0 }, { "l1_osc1_octave", 1 }, { "l1_osc1_level", 75.0f },
            { "l1_osc2_level", 35.0f }, { "l1_mix_drive", 20.0f },
            { "l1_env1_decay", 0.5f }, { "l1_env1_sustain", 80.0f }, { "l1_env1_release", 0.12f },
            { "l1_env2_decay", 0.2f }, { "l1_env2_sustain", 10.0f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 280.0f }, { "l1_ladder_env2", 25.0f },
            { "l1_ladder_keytrack", 25.0f } },
          {} },
        { "f-bass-2", "Rubber Kerb", Kind::bass, "bass,squelch,mono",
          "Pulse and saw with a resonant filter that snaps shut.",
          { { "l1_voice_mode", 2 }, { "l1_glide", 0.04f }, { "l1_osc1_wave", 2 }, { "l1_osc1_width", 42.0f },
            { "l1_osc1_level", 65.0f }, { "l1_osc2_level", 45.0f }, { "l1_osc2_freq", -0.05f },
            { "l1_env1_decay", 0.45f }, { "l1_env1_sustain", 55.0f }, { "l1_env1_release", 0.09f },
            { "l1_env2_decay", 0.14f }, { "l1_env2_sustain", 5.0f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 190.0f }, { "l1_ladder_env2", 55.0f }, { "l1_ladder_res", 55.0f },
            { "l1_ladder_keytrack", 40.0f }, { "l1_velocity_sens", 65.0f } },
          {} },
        { "f-brass-1", "Warm Fanfare", Kind::brass, "brass,warm,section",
          "Three saws whose filter swells open, with late vibrato and a hall reverb.",
          { { "l1_osc1_level", 50.0f }, { "l1_osc2_level", 45.0f }, { "l1_osc2_freq", 0.09f },
            { "l1_osc3_level", 30.0f }, { "l1_osc3_octave", 1 },
            { "l1_env1_attack", 0.08f }, { "l1_env1_sustain", 88.0f }, { "l1_env1_release", 0.25f },
            { "l1_env2_attack", 0.16f }, { "l1_env2_decay", 0.7f }, { "l1_env2_sustain", 62.0f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 520.0f }, { "l1_ladder_env2", 48.0f },
            { "l1_ladder_keytrack", 50.0f },
            { "l1_lfo1_rate", 5.0f }, { "l1_lfo1_delay", 0.5f }, { "l1_lfo1_fade_in", 0.8f },
            { "global_reverb_on", 1 }, { "global_reverb_type", 1 }, { "global_reverb_decay", 2.0f },
            { "global_reverb_mix", 18.0f } },
          { { 0, S::lfo1, D::osc1Pitch, 0.7f }, { 0, S::lfo1, D::osc2Pitch, 0.7f } } },
        { "f-brass-2", "Tin Parade", Kind::brass, "brass,bright,stab",
          "Saw and pulse with a fast, bright filter opening.",
          { { "l1_osc1_level", 55.0f }, { "l1_osc2_wave", 2 }, { "l1_osc2_width", 28.0f }, { "l1_osc2_level", 45.0f },
            { "l1_osc2_freq", 0.05f }, { "l1_mix_drive", 25.0f },
            { "l1_env1_attack", 0.09f }, { "l1_env1_decay", 0.4f }, { "l1_env1_sustain", 75.0f },
            { "l1_env1_release", 0.12f },
            { "l1_env2_attack", 0.07f }, { "l1_env2_decay", 0.3f }, { "l1_env2_sustain", 55.0f },
            { "l1_svf_on", 0 }, { "l1_ladder_cutoff", 1100.0f }, { "l1_ladder_env2", 40.0f }, { "l1_ladder_res", 12.0f },
            { "l1_ladder_keytrack", 55.0f }, { "l1_velocity_sens", 70.0f } },
          {} },
        { "f-keys-1", "Quiet Parlour", Kind::keys, "keys,soft,electric",
          "Two triangles an octave apart with a short bright start and a slow fade.",
          { { "l1_osc1_wave", 0 }, { "l1_osc1_level", 75.0f }, { "l1_osc2_wave", 0 }, { "l1_osc2_octave", 3 },
            { "l1_osc2_level", 22.0f }, { "l1_mix_drive", 22.0f },
            { "l1_env1_attack", 0.002f }, { "l1_env1_decay", 3.0f }, { "l1_env1_sustain", 10.0f },
            { "l1_env1_release", 0.35f },
            { "l1_env2_decay", 0.5f }, { "l1_env2_sustain", 10.0f },
            { "l1_svf_cutoff", 2400.0f }, { "l1_svf_env2", 25.0f }, { "l1_ladder_on", 0 }, { "l1_svf_keytrack", 60.0f },
            { "l1_velocity_sens", 75.0f }, { "l1_lfo1_rate", 4.2f },
            { "l1_phaser_on", 1 }, { "l1_phaser_rate", 0.35f }, { "l1_phaser_depth", 35.0f }, { "l1_phaser_mix", 30.0f } },
          { { 0, S::lfo1, D::ampLevel, 8.0f } } },
        { "f-keys-2", "Amber Tines", Kind::keys, "keys,bell,fm",
          "A triangle frequency-modulated by a higher one, fading while held.",
          { { "l1_osc1_wave", 0 }, { "l1_osc1_level", 75.0f }, { "l1_osc2_wave", 0 }, { "l1_osc2_octave", 4 },
            { "l1_osc2_level", 0.0f }, { "l1_osc1_fm_from", 1 }, { "l1_osc1_fm", 8.0f },
            { "l1_env1_attack", 0.002f }, { "l1_env1_decay", 2.2f }, { "l1_env1_sustain", 12.0f },
            { "l1_env1_release", 0.4f },
            { "l1_env3_decay", 0.35f }, { "l1_env3_sustain", 0.0f },
            { "l1_svf_cutoff", 7000.0f }, { "l1_ladder_on", 0 }, { "l1_velocity_sens", 70.0f },
            { "l1_chorus_on", 1 }, { "l1_chorus_rate", 0.6f }, { "l1_chorus_depth", 30.0f }, { "l1_chorus_mix", 30.0f } },
          { { 0, S::envelope3, D::osc1Fm, 18.0f } } },
    };
    return list;
}

const Recipe* find (const std::string& id)
{
    for (const auto* list : { &sounds(), &starters() })
        for (const auto& recipe : *list)
            if (id == recipe.id)
                return &recipe;
    return nullptr;
}

Sound build (const Recipe& recipe, int* problems)
{
    Sound sound { defaultValues(), {} };
    int bad = 0;
    const auto& table = params::table();
    for (const auto& setting : recipe.settings)
    {
        const int index = params::indexOf (setting.id);
        if (index < 0)
        {
            ++bad;
            continue;
        }
        const auto& info = table[static_cast<std::size_t> (index)];
        const float limited = params::limit (info, setting.value);
        bad += limited != setting.value || ! params::isInPreset (info) ? 1 : 0;
        sound.values[static_cast<std::size_t> (index)] = limited;
    }
    std::array<int, numLayers> used {};
    for (const auto& cable : recipe.cables)
    {
        if (cable.layer < 0 || cable.layer >= numLayers)
        {
            ++bad;
            continue;
        }
        const int slot = used[static_cast<std::size_t> (cable.layer)]++;
        const std::string number = (slot + 1 < 10 ? "0" : "") + std::to_string (slot + 1);
        const int index = params::indexOf ("l" + std::to_string (cable.layer + 1) + "_route" + number + "_depth");
        if (index < 0 || cable.depthPercent < -100.0f || cable.depthPercent > 100.0f)
        {
            ++bad;
            continue;
        }
        sound.routes[static_cast<std::size_t> (cable.layer)][static_cast<std::size_t> (slot)]
            = { cable.source, cable.dest, cable.via };
        sound.values[static_cast<std::size_t> (index)] = cable.depthPercent;
    }
    if (problems != nullptr)
        *problems = bad;
    return sound;
}
} // namespace synth::factory
