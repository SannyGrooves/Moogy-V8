#include "synth/Parameters.h"

#include <cmath>

namespace synth::params
{
namespace
{
    using List = std::vector<Choice>;

    // HOW TO CHANGE a label: edit the first string. Never edit a stored name or reorder
    // a list after a build has been shared.
    const List waves   { { "Triangle", "triangle" }, { "Saw", "saw" }, { "Pulse", "pulse" } };
    const List octaves { { "32'", "32" }, { "16'", "16" }, { "8'", "8" }, { "4'", "4" }, { "2'", "2" } };
    const List offOn   { { "Off", "off" }, { "On", "on" } };
    const List svfModes { { "Low-pass", "lowpass" }, { "High-pass", "highpass" }, { "Band-pass", "bandpass" }, { "Notch", "notch" } };
    const List routings { { "Series", "series" }, { "Parallel", "parallel" } };
    const List lfoWaves { { "Sine", "sine" }, { "Triangle", "triangle" }, { "Saw", "saw" }, { "Ramp", "ramp" },
                          { "Square", "square" }, { "Sample and hold", "samplehold" } };
    const List divisions {
        { "8 bars", "8bar" }, { "4 bars", "4bar" }, { "2 bars", "2bar" }, { "1 bar", "1bar" },
        { "1/2", "1/2" }, { "1/4", "1/4" }, { "1/8", "1/8" }, { "1/16", "1/16" }, { "1/32", "1/32" }, { "1/64", "1/64" },
        { "1/2 dotted", "1/2d" }, { "1/4 dotted", "1/4d" }, { "1/8 dotted", "1/8d" }, { "1/16 dotted", "1/16d" }, { "1/32 dotted", "1/32d" },
        { "1/2 triplet", "1/2t" }, { "1/4 triplet", "1/4t" }, { "1/8 triplet", "1/8t" }, { "1/16 triplet", "1/16t" }, { "1/32 triplet", "1/32t" } };
    const List voiceModes { { "Poly", "poly" }, { "Mono", "mono" }, { "Legato", "legato" } };
    const List oscTypes { { "Analog", "analog" }, { "Drawn", "drawn" }, { "Wavetable", "wavetable" } };
    // For each oscillator: off, or one of the other two.
    const List fmSources[numOscillators] = {
        { { "Off", "off" }, { "Osc 2", "osc2" }, { "Osc 3", "osc3" } },
        { { "Off", "off" }, { "Osc 1", "osc1" }, { "Osc 3", "osc3" } },
        { { "Off", "off" }, { "Osc 1", "osc1" }, { "Osc 2", "osc2" } } };
    const List multibandModes { { "Auto", "auto" }, { "Manual", "manual" } };
    const List filterFmSources { { "Off", "off" }, { "Osc 1", "osc1" }, { "Osc 2", "osc2" }, { "Osc 3", "osc3" } };
    // The voicings of synth/Tube.h, in its order. Some carry general valve type numbers
    // as labels; none is measured from or modelled on a real valve.
    const List tubeTypes { { "Off", "off" }, { "Clean", "clean" }, { "Subtle", "subtle" }, { "Warm", "warm" },
        { "Tube ECC83", "ecc83" }, { "Russian Tube", "russian" }, { "NOS Tube", "nos" }, { "Tube ECC81", "ecc81" },
        { "Tube ECC82", "ecc82" }, { "Tube ECC88", "ecc88" }, { "Pentode EF86", "ef86" }, { "Power EL34", "el34" },
        { "Power EL84", "el84" }, { "Power 6L6", "6l6" }, { "Power 6V6", "6v6" }, { "Power KT88", "kt88" },
        { "Single 300B", "300b" }, { "Single 2A3", "2a3" }, { "Push-Pull", "pushpull" },
        { "Starved Plate", "starved" }, { "Triple Stage", "triplestage" } };
    const List saturationTypes { { "Off", "off" }, { "Valve", "valve" }, { "Transformer", "transformer" } };
    // Delay 2's lengths, in the order of delay2Quarters.
    const List delay2Divisions {
        { "1 bar", "1bar" }, { "1/2", "1/2" }, { "1/4", "1/4" }, { "1/8", "1/8" }, { "1/16", "1/16" }, { "1/32", "1/32" },
        { "1/2 dotted", "1/2d" }, { "1/4 dotted", "1/4d" }, { "1/8 dotted", "1/8d" }, { "1/16 dotted", "1/16d" }, { "1/32 dotted", "1/32d" },
        { "1/2 triplet", "1/2t" }, { "1/4 triplet", "1/4t" }, { "1/8 triplet", "1/8t" }, { "1/16 triplet", "1/16t" }, { "1/32 triplet", "1/32t" } };
    const List reverbEngines { { "Algorithmic", "algorithmic" }, { "IR", "ir" } };
    const List chorusModes { { "Chorus", "chorus" }, { "Flanger", "flanger" } };
    const List arpModes { { "Up", "up" }, { "Down", "down" }, { "Up and down", "updown" }, { "As played", "asplayed" },
                          { "Random", "random" }, { "Chord", "chord" } };
    const List stepRates { { "1/4", "1/4" }, { "1/4 triplet", "1/4t" }, { "1/8", "1/8" }, { "1/8 triplet", "1/8t" },
                           { "1/16", "1/16" }, { "1/16 triplet", "1/16t" }, { "1/32", "1/32" } };
    const List arpSteps { { "Play", "play" }, { "Rest", "rest" }, { "Tie", "tie" }, { "Ratchet 2", "ratchet2" },
                          { "Ratchet 3", "ratchet3" }, { "Ratchet 4", "ratchet4" } };
    const List reverbTypes { { "Room", "room" }, { "Hall", "hall" }, { "Plate", "plate" }, { "Shimmer", "shimmer" },
                             { "Space", "space" } };
    const List clockSources { { "Host", "host" }, { "Auto", "auto" }, { "MIDI clock", "midi" }, { "Internal", "internal" } };
    const List sequencerModes { { "Notes", "notes" }, { "Gate arpeggiator", "gatearp" } };
    const List snapshotChoices { { "None", "none" }, { "Snapshot 1", "1" }, { "Snapshot 2", "2" },
                                 { "Snapshot 3", "3" }, { "Snapshot 4", "4" } };

    std::vector<Info> build()
    {
        std::vector<Info> t;
        t.reserve (count);

        const auto add = [&t] (std::string id, std::string name, Field field, int index, Mapping mapping,
                               float lo, float hi, float def, Unit unit)
        {
            Info i;
            i.id = std::move (id);
            i.name = std::move (name);
            i.field = field;
            i.index = index;
            i.mapping = mapping;
            i.minimum = lo;
            i.maximum = hi;
            i.defaultValue = def;
            i.unit = unit;
            t.push_back (std::move (i));
        };
        const auto choice = [&] (std::string id, std::string name, Field field, int index, const List& list, int def)
        {
            add (std::move (id), std::move (name), field, index, Mapping::steps,
                 0.0f, static_cast<float> (list.size() - 1), static_cast<float> (def), Unit::none);
            t.back().choices = list;
        };
        const auto n = [] (int i) { return std::to_string (i + 1); };
        constexpr auto lin = Mapping::linear, logarithmic = Mapping::log, cube = Mapping::cubic, step = Mapping::steps;

        for (int o = 0; o < numOscillators; ++o)
            choice ("l1_osc" + n (o) + "_wave", "L1 Osc " + n (o) + " Wave", Field::oscWave, o, waves, 1);
        for (int o = 0; o < numOscillators; ++o)
            choice ("l1_osc" + n (o) + "_octave", "L1 Osc " + n (o) + " Octave", Field::oscOctave, o, octaves, 2);
        for (int o = 0; o < numOscillators; ++o)
            add ("l1_osc" + n (o) + "_freq", "L1 Osc " + n (o) + " Frequency", Field::oscFreq, o, lin, -7.0f, 7.0f, 0.0f, Unit::semitones);
        for (int o = 0; o < numOscillators; ++o)
            add ("l1_osc" + n (o) + "_shape", "L1 Osc " + n (o) + " Shape", Field::oscShape, o, lin, 0.0f, 100.0f, 0.0f, Unit::percent);
        for (int o = 0; o < numOscillators; ++o)
            add ("l1_osc" + n (o) + "_width", "L1 Osc " + n (o) + " Pulse Width", Field::oscWidth, o, lin, 5.0f, 95.0f, 50.0f, Unit::percent);
        for (int o = 1; o < numOscillators; ++o)
            choice ("l1_osc" + n (o) + "_sync", "L1 Osc " + n (o) + " Sync", Field::oscSync, o, offOn, 0);
        for (int o = 0; o < numOscillators; ++o)
            add ("l1_osc" + n (o) + "_level", "L1 Osc " + n (o) + " Level", Field::oscLevel, o, lin, 0.0f, 100.0f, o == 0 ? 70.0f : 0.0f, Unit::percent);
        add ("l1_noise_level", "L1 Noise Level", Field::noiseLevel, 0, lin, 0.0f, 100.0f, 0.0f, Unit::percent);
        add ("l1_mix_drive", "L1 Mixer Drive", Field::mixerDrive, 0, lin, 0.0f, 100.0f, 0.0f, Unit::percent);

        const char* const filterId[]   = { "svf", "ladder" };
        const char* const filterName[] = { "SVF", "Ladder" };
        for (int f = 0; f < 2; ++f)
            choice (std::string ("l1_") + filterId[f] + "_on", std::string ("L1 ") + filterName[f] + " On", Field::filterOn, f, offOn, 1);
        choice ("l1_svf_mode", "L1 SVF Mode", Field::svfMode, 0, svfModes, 0);
        for (int f = 0; f < 2; ++f)
            add (std::string ("l1_") + filterId[f] + "_cutoff", std::string ("L1 ") + filterName[f] + " Cutoff",
                 Field::filterCutoff, f, logarithmic, 20.0f, 20000.0f, 20000.0f, Unit::hertz);
        for (int f = 0; f < 2; ++f)
            add (std::string ("l1_") + filterId[f] + "_res", std::string ("L1 ") + filterName[f] + " Resonance",
                 Field::filterResonance, f, lin, 0.0f, 100.0f, 0.0f, Unit::percent);
        for (int f = 0; f < 2; ++f)
            add (std::string ("l1_") + filterId[f] + "_keytrack", std::string ("L1 ") + filterName[f] + " Key Tracking",
                 Field::filterKeyTracking, f, lin, 0.0f, 200.0f, 0.0f, Unit::percent);
        for (int f = 0; f < 2; ++f)
            add (std::string ("l1_") + filterId[f] + "_env2", std::string ("L1 ") + filterName[f] + " Env 2 Amount",
                 Field::filterEnvelope, f, lin, -100.0f, 100.0f, 0.0f, Unit::percent);
        choice ("l1_filter_routing", "L1 Filter Routing", Field::filterRouting, 0, routings, 0);

        for (int e = 0; e < numEnvelopes; ++e)
        {
            add ("l1_env" + n (e) + "_delay", "L1 Env " + n (e) + " Delay", Field::envDelay, e, cube, 0.0f, 20.0f, 0.0f, Unit::seconds);
            add ("l1_env" + n (e) + "_hold", "L1 Env " + n (e) + " Hold", Field::envHold, e, cube, 0.0f, 20.0f, 0.0f, Unit::seconds);
        }
        for (int e = 0; e < numEnvelopes; ++e)
            add ("l1_env" + n (e) + "_attack", "L1 Env " + n (e) + " Attack", Field::envAttack, e, logarithmic, 0.001f, 20.0f, 0.005f, Unit::seconds);
        for (int e = 0; e < numEnvelopes; ++e)
            add ("l1_env" + n (e) + "_decay", "L1 Env " + n (e) + " Decay", Field::envDecay, e, logarithmic, 0.001f, 20.0f, 0.3f, Unit::seconds);
        for (int e = 0; e < numEnvelopes; ++e)
            add ("l1_env" + n (e) + "_sustain", "L1 Env " + n (e) + " Sustain", Field::envSustain, e, lin, 0.0f, 100.0f, 70.0f, Unit::percent);
        for (int e = 0; e < numEnvelopes; ++e)
            add ("l1_env" + n (e) + "_release", "L1 Env " + n (e) + " Release", Field::envRelease, e, logarithmic, 0.001f, 20.0f, 0.2f, Unit::seconds);
        add ("l1_velocity_sens", "L1 Velocity Sensitivity", Field::velocitySensitivity, 0, lin, 0.0f, 100.0f, 50.0f, Unit::percent);

        for (int l = 0; l < numLfos; ++l)
            choice ("l1_lfo" + n (l) + "_wave", "L1 LFO " + n (l) + " Wave", Field::lfoWave, l, lfoWaves, 0);
        for (int l = 0; l < numLfos; ++l)
            add ("l1_lfo" + n (l) + "_rate", "L1 LFO " + n (l) + " Rate", Field::lfoRate, l, logarithmic, 0.01f, 1000.0f, 2.0f, Unit::hertz);
        for (int l = 0; l < numLfos; ++l)
            choice ("l1_lfo" + n (l) + "_sync", "L1 LFO " + n (l) + " Sync", Field::lfoSync, l, offOn, 0);
        for (int l = 0; l < numLfos; ++l)
            choice ("l1_lfo" + n (l) + "_division", "L1 LFO " + n (l) + " Length", Field::lfoDivision, l, divisions, 5);

        choice ("l1_voice_mode", "L1 Voice Mode", Field::voiceMode, 0, voiceModes, 0);
        add ("l1_unison", "L1 Unison", Field::unison, 0, step, 1.0f, 8.0f, 1.0f, Unit::voices);
        add ("l1_detune", "L1 Unison Detune", Field::detune, 0, lin, 0.0f, 100.0f, 10.0f, Unit::cents);
        add ("l1_glide", "L1 Glide", Field::glide, 0, cube, 0.0f, 10.0f, 0.0f, Unit::seconds);
        for (int r = 0; r < numRoutes; ++r)
        {
            const std::string two = (r + 1 < 10 ? "0" : "") + std::to_string (r + 1);
            add ("l1_route" + two + "_depth", "L1 Route " + two + " Depth", Field::routeDepth, r, lin, -100.0f, 100.0f, 0.0f, Unit::percent);
        }

        add ("global_bend_range", "Pitch Bend Range", Field::bendRange, 0, step, 0.0f, 24.0f, 2.0f, Unit::semitones);
        add ("global_output_level", "Output Level", Field::outputLevel, 0, lin, -60.0f, 6.0f, 0.0f, Unit::decibels);
        for (int i = 0; i < numOriginalLayerParameters; ++i)
            t[static_cast<std::size_t> (i)].layer = 0;

        // ---------------- Phases 4 to 21. Every range and default here is a guess.

        // The 87 added parameters of one layer (97 before 1.3 removed the pattern filter and tracker).
        const auto addLayer = [&] (int layer)
        {
            const std::string id = "l" + n (layer) + "_", name = "L" + n (layer) + " ";
            const auto from = t.size();
            const auto knob = [&] (const std::string& i, const std::string& text, Field field, int index, Mapping mapping,
                                   float lo, float hi, float def, Unit unit)
            { add (id + i, name + text, field, index, mapping, lo, hi, def, unit); };
            const auto list = [&] (const std::string& i, const std::string& text, Field field, int index,
                                   const List& choices, int def)
            { choice (id + i, name + text, field, index, choices, def); };
            const auto amount = [&] (const std::string& i, const std::string& text, Field field, int index, float def)
            { knob (i, text, field, index, lin, 0.0f, 100.0f, def, Unit::percent); };

            list ("on", "On", Field::layerOn, 0, offOn, layer == 0 ? 1 : 0);
            knob ("level", "Level", Field::layerLevel, 0, lin, -60.0f, 6.0f, 0.0f, Unit::decibels);
            knob ("pan", "Pan", Field::layerPan, 0, lin, -100.0f, 100.0f, 0.0f, Unit::percent);
            list ("mute", "Mute", Field::layerMute, 0, offOn, 0);
            list ("solo", "Solo", Field::layerSolo, 0, offOn, 0);
            knob ("key_low", "Lowest Key", Field::keyLow, 0, step, 0.0f, 127.0f, 0.0f, Unit::note);
            knob ("key_high", "Highest Key", Field::keyHigh, 0, step, 0.0f, 127.0f, 127.0f, Unit::note);

            for (int o = 0; o < numOscillators; ++o)
                list ("osc" + n (o) + "_type", "Osc " + n (o) + " Type", Field::oscType, o, oscTypes, 0);
            for (int o = 0; o < numOscillators; ++o)
                amount ("osc" + n (o) + "_position", "Osc " + n (o) + " Table Position", Field::oscPosition, o, 0.0f);
            for (int o = 0; o < numOscillators; ++o)
                list ("osc" + n (o) + "_fm_from", "Osc " + n (o) + " FM Source", Field::oscFmFrom, o, fmSources[o], 0);
            for (int o = 0; o < numOscillators; ++o)
                amount ("osc" + n (o) + "_fm", "Osc " + n (o) + " FM Amount", Field::oscFm, o, 0.0f);
            list ("filter_fm_from", "Filter FM Source", Field::filterFmFrom, 0, filterFmSources, 0);
            amount ("svf_fm", "SVF FM Amount", Field::filterFm, 0, 0.0f);
            amount ("ladder_fm", "Ladder FM Amount", Field::filterFm, 1, 0.0f);

            for (int l = 0; l < numLfos; ++l)
                amount ("lfo" + n (l) + "_variation", "LFO " + n (l) + " Variation", Field::lfoVariation, l, 0.0f);
            for (int l = 0; l < numLfos; ++l)
                knob ("lfo" + n (l) + "_delay", "LFO " + n (l) + " Delay", Field::lfoDelay, l, cube, 0.0f, 10.0f, 0.0f, Unit::seconds);
            for (int l = 0; l < numLfos; ++l)
                knob ("lfo" + n (l) + "_fade_in", "LFO " + n (l) + " Fade In", Field::lfoFadeIn, l, cube, 0.0f, 10.0f, 0.0f, Unit::seconds);
            for (int l = 0; l < numLfos; ++l)
                knob ("lfo" + n (l) + "_fade_out", "LFO " + n (l) + " Fade Out", Field::lfoFadeOut, l, cube, 0.0f, 10.0f, 0.0f, Unit::seconds);

            list ("sat_type", "Saturation Type", Field::saturationType, 0, saturationTypes, 0);
            amount ("sat_drive", "Saturation Drive", Field::saturationDrive, 0, 30.0f);
            amount ("sat_mix", "Saturation Mix", Field::saturationMix, 0, 100.0f);

            list ("fxlp_on", "Effect Low-pass On", Field::lowPassOn, 0, offOn, 0);
            knob ("fxlp_cutoff", "Effect Low-pass Cutoff", Field::lowPassCutoff, 0, logarithmic, 20.0f, 20000.0f, 20000.0f, Unit::hertz);
            amount ("fxlp_res", "Effect Low-pass Resonance", Field::lowPassResonance, 0, 0.0f);

            list ("ring_on", "Ring Modulator On", Field::ringOn, 0, offOn, 0);
            knob ("ring_freq", "Ring Frequency", Field::ringFrequency, 0, logarithmic, 1.0f, 5000.0f, 200.0f, Unit::hertz);
            amount ("ring_mix", "Ring Mix", Field::ringMix, 0, 50.0f);

            list ("phaser_on", "Phaser On", Field::phaserOn, 0, offOn, 0);
            knob ("phaser_rate", "Phaser Rate", Field::phaserRate, 0, logarithmic, 0.02f, 10.0f, 0.5f, Unit::hertz);
            amount ("phaser_depth", "Phaser Depth", Field::phaserDepth, 0, 50.0f);
            knob ("phaser_feedback", "Phaser Feedback", Field::phaserFeedback, 0, lin, -90.0f, 90.0f, 30.0f, Unit::percent);
            amount ("phaser_mix", "Phaser Mix", Field::phaserMix, 0, 50.0f);

            list ("delay_on", "Delay On", Field::delayOn, 0, offOn, 0);
            list ("delay_sync", "Delay Sync", Field::delaySync, 0, offOn, 0);
            knob ("delay_time", "Delay Time", Field::delayTime, 0, logarithmic, 0.001f, 2.0f, 0.375f, Unit::seconds);
            knob ("delay_feedback", "Delay Feedback", Field::delayFeedback, 0, lin, 0.0f, 95.0f, 30.0f, Unit::percent);
            amount ("delay_mix", "Delay Mix", Field::delayMix, 0, 25.0f);
            list ("delay_division", "Delay Length", Field::delayDivision, 0, divisions, 6);

            // 1.3 removed the pattern filter (l#_pattern_on, _type, _division, _depth, _res,
            // _mix) and the tracking oscillator (l#_tracker_on, _wave, _interval, _mix), D069.
            // Their IDs are never reused; files that have them still load and ignore them.

            list ("chorus_on", "Chorus On", Field::chorusOn, 0, offOn, 0);
            list ("chorus_mode", "Chorus Mode", Field::chorusMode, 0, chorusModes, 0);
            knob ("chorus_rate", "Chorus Rate", Field::chorusRate, 0, logarithmic, 0.05f, 5.0f, 0.8f, Unit::hertz);
            amount ("chorus_depth", "Chorus Depth", Field::chorusDepth, 0, 50.0f);
            knob ("chorus_feedback", "Chorus Feedback", Field::chorusFeedback, 0, lin, -90.0f, 90.0f, 0.0f, Unit::percent);
            amount ("chorus_mix", "Chorus Mix", Field::chorusMix, 0, 50.0f);

            list ("arp_on", "Arpeggiator On", Field::arpOn, 0, offOn, 0);
            list ("arp_mode", "Arpeggiator Mode", Field::arpMode, 0, arpModes, 0);
            list ("arp_rate", "Arpeggiator Rate", Field::arpRate, 0, stepRates, 4);
            knob ("arp_octaves", "Arpeggiator Octaves", Field::arpOctaves, 0, step, 1.0f, static_cast<float> (maxArpOctaves), 1.0f, Unit::none);
            knob ("arp_gate", "Arpeggiator Gate", Field::arpGate, 0, lin, 5.0f, 100.0f, 50.0f, Unit::percent);
            list ("arp_hold", "Arpeggiator Hold", Field::arpHold, 0, offOn, 0);
            knob ("arp_length", "Arpeggiator Lane Length", Field::arpLength, 0, step, 1.0f, static_cast<float> (numArpSteps),
                  static_cast<float> (numArpSteps), Unit::none);
            for (int s = 0; s < numArpSteps; ++s)
                list ("arp_step" + std::string (s < 9 ? "0" : "") + n (s), "Arpeggiator Step " + n (s), Field::arpStep, s, arpSteps, 0);

            for (auto i = from; i < t.size(); ++i)
            {
                t[i].layer = layer;
                t[i].versionHint = 2;
            }
        };

        addLayer (0);
        for (int layer = 1; layer < numLayers; ++layer)
        {
            // The same controls as layer 1's first 137, under this layer's IDs.
            for (int i = 0; i < numOriginalLayerParameters; ++i)
            {
                Info copy = t[static_cast<std::size_t> (i)];
                copy.id.replace (0, 2, "l" + n (layer));
                copy.name.replace (0, 2, "L" + n (layer));
                copy.layer = layer;
                copy.versionHint = 2;
                t.push_back (std::move (copy));
            }
            addLayer (layer);
        }

        const auto globalsFrom = t.size();
        choice ("global_reverb_on", "Reverb On", Field::reverbOn, 0, offOn, 0);
        choice ("global_reverb_type", "Reverb Type", Field::reverbType, 0, reverbTypes, 0);
        add ("global_reverb_decay", "Reverb Decay", Field::reverbDecay, 0, logarithmic, 0.1f, 30.0f, 2.0f, Unit::seconds);
        add ("global_reverb_mix", "Reverb Mix", Field::reverbMix, 0, lin, 0.0f, 100.0f, 20.0f, Unit::percent);
        choice ("global_clock_source", "Clock Source", Field::clockSource, 0, clockSources, 0);
        add ("global_tempo", "Internal Tempo", Field::internalTempo, 0, lin, 20.0f, 300.0f, 120.0f, Unit::bpm);
        choice ("global_seq_on", "Sequencer On", Field::sequencerOn, 0, offOn, 0);
        choice ("global_seq_mode", "Sequencer Mode", Field::sequencerMode, 0, sequencerModes, 0);
        add ("global_seq_steps", "Sequencer Steps", Field::sequencerSteps, 0, step, 1.0f, static_cast<float> (numSequencerSteps),
             static_cast<float> (numSequencerSteps), Unit::none);
        choice ("global_seq_rate", "Sequencer Rate", Field::sequencerRate, 0, stepRates, 4);
        add ("global_seq_gate", "Sequencer Gate", Field::sequencerGate, 0, lin, 5.0f, 100.0f, 50.0f, Unit::percent);
        add ("global_seq_slew", "Sequencer Snapshot Slew", Field::sequencerSlew, 0, cube, 0.0f, 2.0f, 0.05f, Unit::seconds);
        choice ("global_seq_key_transpose", "Sequencer Key Transpose", Field::sequencerKeyTranspose, 0, offOn, 1);
        for (int s = 0; s < numSequencerSteps; ++s)
        {
            const std::string two = (s < 9 ? "0" : "") + n (s);
            add ("global_seq_step" + two + "_transpose", "Sequencer Step " + n (s) + " Transpose", Field::stepTranspose, s,
                 step, -24.0f, 24.0f, 0.0f, Unit::semitones);
            choice ("global_seq_step" + two + "_gate", "Sequencer Step " + n (s) + " Gate", Field::stepGate, s, offOn, 1);
            choice ("global_seq_step" + two + "_snapshot", "Sequencer Step " + n (s) + " Snapshot", Field::stepSnapshot, s,
                    snapshotChoices, 0);
        }
        for (auto i = globalsFrom; i < t.size(); ++i)
            t[i].versionHint = 2;

        // Phase 24 (F22). Range and default are choices, not measurements.
        add ("global_xy_x", "XY Pad X", Field::padX, 0, lin, -100.0f, 100.0f, 0.0f, Unit::percent);
        add ("global_xy_y", "XY Pad Y", Field::padY, 0, lin, -100.0f, 100.0f, 0.0f, Unit::percent);
        for (auto i = t.size() - static_cast<std::size_t> (numPadParameters); i < t.size(); ++i)
            t[i].versionHint = 3;

        // The tube stage (docs/TUBE_AND_FINAL_PLAN.md), at the end so that nothing moves.
        for (int l = 0; l < numLayers; ++l)
        {
            const auto first = t.size();
            const std::string id = "l" + n (l) + "_tube_", name = "L" + n (l) + " Tube ";
            choice (id + "type", name + "Voicing", Field::tubeType, 0, tubeTypes, 0);
            add (id + "saturation", name + "Saturation", Field::tubeSaturation, 0, lin, 0.0f, 200.0f, 100.0f, Unit::percent);
            add (id + "warmth", name + "Warmth", Field::tubeWarmth, 0, lin, 0.0f, 100.0f, 0.0f, Unit::percent);
            add (id + "colour", name + "Colour", Field::tubeColour, 0, lin, -100.0f, 100.0f, 0.0f, Unit::lean);
            for (auto i = first; i < t.size(); ++i)
            {
                t[i].versionHint = 4;
                t[i].layer = l;
            }
        }

        // The output multiband compressor (docs/MULTIBAND_OUTPUT_PLAN.md), at the end so
        // that nothing moves. Ranges and defaults are guesses, not judged by ear.
        {
            using M = MultibandSettings;
            const auto first = t.size();
            choice ("global_mb_on", "Multiband On", Field::multibandOn, 0, offOn, 1);
            choice ("global_mb_mode", "Multiband Mode", Field::multibandMode, 0, multibandModes, 0);
            add ("global_mb_threshold", "Multiband Threshold", Field::multibandThreshold, 0, lin,
                 M::minThresholdDb, M::maxThresholdDb, M::defaultThresholdDb, Unit::decibels);
            add ("global_mb_ratio", "Multiband Ratio", Field::multibandRatio, 0, logarithmic,
                 M::minRatio, M::maxRatio, M::defaultRatio, Unit::ratio);
            add ("global_mb_knee", "Multiband Knee", Field::multibandKnee, 0, lin,
                 M::minKneeDb, M::maxKneeDb, M::defaultKneeDb, Unit::decibels);
            add ("global_mb_attack", "Multiband Attack", Field::multibandAttack, 0, logarithmic,
                 M::minAttackMs / 1000.0f, M::maxAttackMs / 1000.0f, M::defaultAttackMs / 1000.0f, Unit::seconds);
            add ("global_mb_release", "Multiband Release", Field::multibandRelease, 0, logarithmic,
                 M::minReleaseMs / 1000.0f, M::maxReleaseMs / 1000.0f, M::defaultReleaseMs / 1000.0f, Unit::seconds);
            add ("global_mb_mix", "Multiband Dry/Wet", Field::multibandMix, 0, lin, 0.0f, 100.0f, M::defaultMix * 100.0f, Unit::percent);
            add ("global_mb_bass", "Multiband Bass Optimize", Field::multibandBass, 0, lin, 0.0f, 100.0f, M::defaultBassOptimize * 100.0f, Unit::percent);
            for (int b = 0; b < numMultibandBands; ++b)
            {
                const std::string two = (b < 9 ? "0" : "") + n (b);
                add ("global_mb_band" + two + "_gain", "Multiband Band " + n (b) + " Gain", Field::multibandBandGain, b, lin,
                     M::minBandGainDb, M::maxBandGainDb, 0.0f, Unit::decibels);
            }
            // Added after the first 1.3 build was shown: analog warmth.
            add ("global_mb_warmth", "Multiband Analog Warmth", Field::multibandWarmth, 0, lin, 0.0f, 100.0f, M::defaultWarmth * 100.0f, Unit::percent);
            for (auto i = first; i < t.size(); ++i)
                t[i].versionHint = 5;
        }

        // 1.3, second part (D069): the delay filters and delay 2 of each layer, then the
        // reverb's filters and IR engine. At the end so that nothing moves.
        for (int l = 0; l < numLayers; ++l)
        {
            const auto first = t.size();
            const std::string id = "l" + n (l) + "_", name = "L" + n (l) + " ";
            add (id + "delay_lowcut", name + "Delay Low Cut", Field::delayLowCut, 0, logarithmic,
                 minLowCutHz, maxLowCutHz, minLowCutHz, Unit::hertz);
            add (id + "delay_highcut", name + "Delay High Cut", Field::delayHighCut, 0, logarithmic,
                 minHighCutHz, maxHighCutHz, maxHighCutHz, Unit::hertz);
            choice (id + "delay2_on", name + "Delay 2 On", Field::delay2On, 0, offOn, 0);
            choice (id + "delay2_sync", name + "Delay 2 Sync", Field::delay2Sync, 0, offOn, 1);
            choice (id + "delay2_division", name + "Delay 2 Length", Field::delay2Division, 0, delay2Divisions, 8);
            add (id + "delay2_time", name + "Delay 2 Time", Field::delay2Time, 0, logarithmic, 0.001f, maxDelay2Seconds, 0.3f, Unit::seconds);
            add (id + "delay2_feedback", name + "Delay 2 Feedback", Field::delay2Feedback, 0, lin, 0.0f, 95.0f, 35.0f, Unit::percent);
            add (id + "delay2_mix", name + "Delay 2 Mix", Field::delay2Mix, 0, lin, 0.0f, 100.0f, 25.0f, Unit::percent);
            add (id + "delay2_lowcut", name + "Delay 2 Low Cut", Field::delay2LowCut, 0, logarithmic,
                 minLowCutHz, maxLowCutHz, minLowCutHz, Unit::hertz);
            add (id + "delay2_highcut", name + "Delay 2 High Cut", Field::delay2HighCut, 0, logarithmic,
                 minHighCutHz, maxHighCutHz, maxHighCutHz, Unit::hertz);
            choice (id + "delay2_pingpong", name + "Delay 2 Ping-Pong", Field::delay2PingPong, 0, offOn, 0);
            choice (id + "delay2_mod_rate", name + "Delay 2 Modulation Length", Field::delay2ModRate, 0, divisions, 3);
            add (id + "delay2_mod_depth", name + "Delay 2 Modulation Depth", Field::delay2ModDepth, 0, lin, 0.0f, 100.0f, 0.0f, Unit::percent);
            add (id + "delay2_duck", name + "Delay 2 Ducking", Field::delay2Duck, 0, lin, 0.0f, 100.0f, 0.0f, Unit::percent);
            for (auto i = first; i < t.size(); ++i)
            {
                t[i].versionHint = 6;
                t[i].layer = l;
            }
        }
        {
            const auto first = t.size();
            add ("global_reverb_lowcut", "Reverb Low Cut", Field::reverbLowCut, 0, logarithmic,
                 minLowCutHz, maxLowCutHz, minLowCutHz, Unit::hertz);
            add ("global_reverb_highcut", "Reverb High Cut", Field::reverbHighCut, 0, logarithmic,
                 minHighCutHz, maxHighCutHz, maxHighCutHz, Unit::hertz);
            choice ("global_reverb_engine", "Reverb Engine", Field::reverbEngine, 0, reverbEngines, 0);
            add ("global_reverb_ir", "Reverb IR", Field::reverbImpulse, 0, step, 1.0f, static_cast<float> (numImpulses), 1.0f, Unit::none);
            for (auto i = first; i < t.size(); ++i)
                t[i].versionHint = 6;
        }
        return t;
    }

    // F12: the choice (0 off, 1 or 2) and the engine's oscillator number (0 off, 1 to 3).
    int fmOscillatorFor (int osc, int choiceIndex) noexcept
    {
        if (choiceIndex <= 0)
            return 0;
        const int other = choiceIndex - 1;                  // 0 or 1 among the other two
        return (other >= osc ? other + 1 : other) + 1;
    }
    int fmChoiceFor (int osc, int fmFrom) noexcept
    {
        if (fmFrom < 1 || fmFrom > numOscillators || fmFrom - 1 == osc)
            return 0;
        return fmFrom - 1 > osc ? fmFrom - 1 : fmFrom;
    }

    float percent (float v) noexcept { return static_cast<float> (v / 100.0); }
}

const std::vector<Info>& table()
{
    static const std::vector<Info> t = build();
    return t;
}

int indexOf (const std::string& id)
{
    const auto& t = table();
    for (std::size_t i = 0; i < t.size(); ++i)
        if (t[i].id == id)
            return static_cast<int> (i);
    return -1;
}

float limit (const Info& i, float v) noexcept
{
    if (! std::isfinite (v))
        return i.defaultValue;
    v = clampf (v, i.minimum, i.maximum);
    return i.mapping == Mapping::steps ? std::round (v) : v;
}

float fromNormalised (const Info& i, float position) noexcept
{
    const double n = std::isfinite (position) ? clampd (position, 0.0, 1.0) : 0.0;
    if (n <= 0.0) return i.minimum;                   // exact end points
    if (n >= 1.0) return i.maximum;
    const double lo = i.minimum, hi = i.maximum;
    double v = lo;
    switch (i.mapping)
    {
        case Mapping::linear: v = lo + n * (hi - lo); break;
        case Mapping::log:    v = lo * std::pow (hi / lo, n); break;
        case Mapping::cubic:  v = (hi - lo) * n * n * n + lo; break;   // every cubic range starts at 0 today
        case Mapping::steps:  v = lo + std::round (n * (hi - lo)); break;
    }
    // A float position cannot always land on the middle of a range such as -60 to +6 dB.
    // Zero must be reachable exactly (0 dB leaves the audio bit for bit), so values within
    // a hundred-thousandth of the range of zero become zero.
    if (lo < 0.0 && hi > 0.0 && std::abs (v) < 1.0e-5 * (hi - lo))
        v = 0.0;
    return clampf (static_cast<float> (v), i.minimum, i.maximum);
}

float toNormalised (const Info& i, float value) noexcept
{
    const double v = limit (i, value), lo = i.minimum, hi = i.maximum;
    double n = 0.0;
    switch (i.mapping)
    {
        case Mapping::linear:
        case Mapping::steps: n = (v - lo) / (hi - lo); break;
        case Mapping::log:   n = std::log (v / lo) / std::log (hi / lo); break;
        case Mapping::cubic: n = std::cbrt ((v - lo) / (hi - lo)); break;
    }
    return static_cast<float> (clampd (n, 0.0, 1.0));
}

void apply (Patch& p, const Info& i, float value) noexcept
{
    const float v = limit (i, value);
    const int step = static_cast<int> (std::lround (v));
    const auto at = static_cast<std::size_t> (i.index);
    LayerSettings& l = p.layer[static_cast<std::size_t> (i.layer < 0 ? 0 : i.layer)];
    FilterSettings& f = i.index == 0 ? l.svf : l.ladder;
    EffectSettings& x = l.fx;
    ArpSettings& arp = l.arp;
    ReverbSettings& reverb = p.reverb;
    SequencerSettings& seq = p.sequencer;
    const bool on = step == 1;
    switch (i.field)
    {
        case Field::oscWave:             l.osc[at].wave = static_cast<Waveform> (step); break;
        case Field::oscOctave:           l.osc[at].octave = step - 2; break;
        case Field::oscFreq:             l.osc[at].semitones = v; break;
        case Field::oscShape:            l.osc[at].shape = percent (v); break;
        case Field::oscWidth:            l.osc[at].width = percent (v); break;
        case Field::oscSync:             l.osc[at].sync = step == 1; break;
        case Field::oscLevel:            l.osc[at].level = percent (v); break;
        case Field::noiseLevel:          l.noiseLevel = percent (v); break;
        case Field::mixerDrive:          l.drive = percent (v); break;
        case Field::filterOn:            f.on = step == 1; break;
        case Field::svfMode:             l.svfMode = static_cast<SvfMode> (step); break;
        case Field::filterCutoff:        f.cutoffHz = v; break;
        case Field::filterResonance:     f.resonance = percent (v); break;
        case Field::filterKeyTracking:   f.keyTracking = percent (v); break;
        case Field::filterEnvelope:      f.envelopeAmount = percent (v); break;
        case Field::filterRouting:       l.parallel = step == 1; break;
        case Field::envDelay:            l.env[at].delay = v; break;
        case Field::envHold:             l.env[at].hold = v; break;
        case Field::envAttack:           l.env[at].attack = v; break;
        case Field::envDecay:            l.env[at].decay = v; break;
        case Field::envSustain:          l.env[at].sustain = percent (v); break;
        case Field::envRelease:          l.env[at].release = v; break;
        case Field::velocitySensitivity: l.velocitySensitivity = percent (v); break;
        case Field::lfoWave:             l.lfo[at].wave = static_cast<LfoWave> (step); break;
        case Field::lfoRate:             l.lfo[at].rateHz = v; break;
        case Field::lfoSync:             l.lfo[at].sync = step == 1; break;
        case Field::lfoDivision:         l.lfo[at].division = step; break;
        case Field::voiceMode:           l.mode = static_cast<VoiceMode> (step); break;
        case Field::unison:              l.unison = step; break;
        case Field::detune:              l.detuneCents = v; break;
        case Field::glide:               l.glideSeconds = v; break;
        case Field::routeDepth:          l.routes[at].depth = percent (v); break;
        case Field::bendRange:           p.bendRange = v; break;
        case Field::outputLevel:         p.outputLevelDb = v; break;
        case Field::multibandOn:         p.multiband.on = on; break;
        case Field::multibandMode:       p.multiband.automatic = step == 0; break;
        case Field::multibandThreshold:  p.multiband.thresholdDb = v; break;
        case Field::multibandRatio:      p.multiband.ratio = v; break;
        case Field::multibandKnee:       p.multiband.kneeDb = v; break;
        case Field::multibandAttack:     p.multiband.attackMs = v * 1000.0f; break;
        case Field::multibandRelease:    p.multiband.releaseMs = v * 1000.0f; break;
        case Field::multibandMix:        p.multiband.mix = percent (v); break;
        case Field::multibandBass:       p.multiband.bassOptimize = percent (v); break;
        case Field::multibandBandGain:   p.multiband.bandGainDb[static_cast<std::size_t> (i.index)] = v; break;
        case Field::multibandWarmth:     p.multiband.warmth = percent (v); break;

        case Field::layerOn:             l.enabled = on; break;
        case Field::layerLevel:          l.levelDb = v; break;
        case Field::layerPan:            l.pan = percent (v); break;
        case Field::layerMute:           l.mute = on; break;
        case Field::layerSolo:           l.solo = on; break;
        case Field::keyLow:              l.keyLow = step; break;
        case Field::keyHigh:             l.keyHigh = step; break;
        case Field::oscType:             l.osc[at].source = static_cast<OscSource> (step); break;
        case Field::oscPosition:         l.osc[at].position = percent (v); break;
        case Field::oscFmFrom:           l.osc[at].fmFrom = fmOscillatorFor (i.index, step); break;
        case Field::oscFm:               l.osc[at].fmAmount = percent (v); break;
        case Field::filterFmFrom:        l.filterFmFrom = step; break;
        case Field::filterFm:            f.fmAmount = percent (v); break;
        case Field::lfoVariation:        l.lfo[at].variation = percent (v); break;
        case Field::lfoDelay:            l.lfo[at].delaySeconds = v; break;
        case Field::lfoFadeIn:           l.lfo[at].fadeInSeconds = v; break;
        case Field::lfoFadeOut:          l.lfo[at].fadeOutSeconds = v; break;
        case Field::saturationType:      x.saturation = static_cast<SaturationType> (step); break;
        case Field::saturationDrive:     x.saturationDrive = percent (v); break;
        case Field::saturationMix:       x.saturationMix = percent (v); break;
        case Field::lowPassOn:           x.lowPassOn = on; break;
        case Field::lowPassCutoff:       x.lowPassCutoffHz = v; break;
        case Field::lowPassResonance:    x.lowPassResonance = percent (v); break;
        case Field::ringOn:              x.ringOn = on; break;
        case Field::ringFrequency:       x.ringHz = v; break;
        case Field::ringMix:             x.ringMix = percent (v); break;
        case Field::phaserOn:            x.phaserOn = on; break;
        case Field::phaserRate:          x.phaserRateHz = v; break;
        case Field::phaserDepth:         x.phaserDepth = percent (v); break;
        case Field::phaserFeedback:      x.phaserFeedback = percent (v); break;
        case Field::phaserMix:           x.phaserMix = percent (v); break;
        case Field::delayOn:             x.delayOn = on; break;
        case Field::delaySync:           x.delaySync = on; break;
        case Field::delayTime:           x.delaySeconds = v; break;
        case Field::delayFeedback:       x.delayFeedback = percent (v); break;
        case Field::delayMix:            x.delayMix = percent (v); break;
        case Field::delayDivision:       x.delayDivision = step; break;
        case Field::delayLowCut:         x.delayLowCutHz = v; break;
        case Field::delayHighCut:        x.delayHighCutHz = v; break;
        case Field::delay2On:            x.delay2On = on; break;
        case Field::delay2Sync:          x.delay2Sync = on; break;
        case Field::delay2Division:      x.delay2Division = step; break;
        case Field::delay2Time:          x.delay2Seconds = v; break;
        case Field::delay2Feedback:      x.delay2Feedback = percent (v); break;
        case Field::delay2Mix:           x.delay2Mix = percent (v); break;
        case Field::delay2LowCut:        x.delay2LowCutHz = v; break;
        case Field::delay2HighCut:       x.delay2HighCutHz = v; break;
        case Field::delay2PingPong:      x.delay2PingPong = on; break;
        case Field::delay2ModRate:       x.delay2ModDivision = step; break;
        case Field::delay2ModDepth:      x.delay2ModDepth = percent (v); break;
        case Field::delay2Duck:          x.delay2Duck = percent (v); break;
        case Field::reverbLowCut:        reverb.lowCutHz = v; break;
        case Field::reverbHighCut:       reverb.highCutHz = v; break;
        case Field::reverbEngine:        reverb.impulse = on; break;
        case Field::reverbImpulse:       reverb.impulseIndex = step - 1; break;
        case Field::chorusOn:            x.chorusOn = on; break;
        case Field::chorusMode:          x.flanger = on; break;
        case Field::chorusRate:          x.chorusRateHz = v; break;
        case Field::chorusDepth:         x.chorusDepth = percent (v); break;
        case Field::chorusFeedback:      x.chorusFeedback = percent (v); break;
        case Field::chorusMix:           x.chorusMix = percent (v); break;
        case Field::arpOn:               arp.on = on; break;
        case Field::arpMode:             arp.mode = static_cast<ArpMode> (step); break;
        case Field::arpRate:             arp.rate = step; break;
        case Field::arpOctaves:          arp.octaves = step; break;
        case Field::arpGate:             arp.gate = percent (v); break;
        case Field::arpHold:             arp.hold = on; break;
        case Field::arpLength:           arp.length = step; break;
        case Field::arpStep:             arp.step[at] = static_cast<ArpStep> (step); break;
        case Field::reverbOn:            reverb.on = on; break;
        case Field::reverbType:          reverb.type = static_cast<ReverbType> (step); break;
        case Field::reverbDecay:         reverb.decaySeconds = v; break;
        case Field::reverbMix:           reverb.mix = percent (v); break;
        case Field::clockSource:         p.clockSource = static_cast<ClockSource> (step); break;
        case Field::internalTempo:       p.internalTempo = v; break;
        case Field::sequencerOn:         seq.on = on; break;
        case Field::sequencerMode:       seq.mode = static_cast<SequencerMode> (step); break;
        case Field::sequencerSteps:      seq.steps = step; break;
        case Field::sequencerRate:       seq.rate = step; break;
        case Field::sequencerGate:       seq.gateLength = percent (v); break;
        case Field::sequencerSlew:       seq.slewSeconds = v; break;
        case Field::sequencerKeyTranspose: seq.keyTranspose = on; break;
        case Field::stepTranspose:       seq.step[at].transpose = step; break;
        case Field::stepGate:            seq.step[at].gate = on; break;
        case Field::stepSnapshot:        seq.step[at].snapshot = step; break;
        case Field::padX:                p.padX = percent (v); break;
        case Field::padY:                p.padY = percent (v); break;
        case Field::tubeType:            x.tubeType = step; break;
        case Field::tubeSaturation:      x.tubeSaturation = percent (v); break;
        case Field::tubeWarmth:          x.tubeWarmth = percent (v); break;
        case Field::tubeColour:          x.tubeColour = percent (v); break;
    }
}

float read (const Patch& p, const Info& i) noexcept
{
    const auto at = static_cast<std::size_t> (i.index);
    const LayerSettings& l = p.layer[static_cast<std::size_t> (i.layer < 0 ? 0 : i.layer)];
    const FilterSettings& f = i.index == 0 ? l.svf : l.ladder;
    const EffectSettings& x = l.fx;
    const ArpSettings& arp = l.arp;
    const ReverbSettings& reverb = p.reverb;
    const SequencerSettings& seq = p.sequencer;
    const auto flag = [] (bool b) { return b ? 1.0f : 0.0f; };
    const auto whole = [] (int v) { return static_cast<float> (v); };
    const auto asPercent = [] (float v) { return static_cast<float> (v * 100.0); };
    switch (i.field)
    {
        case Field::oscWave:             return whole (static_cast<int> (l.osc[at].wave));
        case Field::oscOctave:           return whole (l.osc[at].octave + 2);
        case Field::oscFreq:             return l.osc[at].semitones;
        case Field::oscShape:            return asPercent (l.osc[at].shape);
        case Field::oscWidth:            return asPercent (l.osc[at].width);
        case Field::oscSync:             return whole (l.osc[at].sync ? 1 : 0);
        case Field::oscLevel:            return asPercent (l.osc[at].level);
        case Field::noiseLevel:          return asPercent (l.noiseLevel);
        case Field::mixerDrive:          return asPercent (l.drive);
        case Field::filterOn:            return whole (f.on ? 1 : 0);
        case Field::svfMode:             return whole (static_cast<int> (l.svfMode));
        case Field::filterCutoff:        return f.cutoffHz;
        case Field::filterResonance:     return asPercent (f.resonance);
        case Field::filterKeyTracking:   return asPercent (f.keyTracking);
        case Field::filterEnvelope:      return asPercent (f.envelopeAmount);
        case Field::filterRouting:       return whole (l.parallel ? 1 : 0);
        case Field::envDelay:            return l.env[at].delay;
        case Field::envHold:             return l.env[at].hold;
        case Field::envAttack:           return l.env[at].attack;
        case Field::envDecay:            return l.env[at].decay;
        case Field::envSustain:          return asPercent (l.env[at].sustain);
        case Field::envRelease:          return l.env[at].release;
        case Field::velocitySensitivity: return asPercent (l.velocitySensitivity);
        case Field::lfoWave:             return whole (static_cast<int> (l.lfo[at].wave));
        case Field::lfoRate:             return l.lfo[at].rateHz;
        case Field::lfoSync:             return whole (l.lfo[at].sync ? 1 : 0);
        case Field::lfoDivision:         return whole (l.lfo[at].division);
        case Field::voiceMode:           return whole (static_cast<int> (l.mode));
        case Field::unison:              return whole (l.unison);
        case Field::detune:              return l.detuneCents;
        case Field::glide:               return l.glideSeconds;
        case Field::routeDepth:          return asPercent (l.routes[at].depth);
        case Field::bendRange:           return p.bendRange;
        case Field::outputLevel:         return p.outputLevelDb;
        case Field::multibandOn:         return flag (p.multiband.on);
        case Field::multibandMode:       return whole (p.multiband.automatic ? 0 : 1);
        case Field::multibandThreshold:  return p.multiband.thresholdDb;
        case Field::multibandRatio:      return p.multiband.ratio;
        case Field::multibandKnee:       return p.multiband.kneeDb;
        case Field::multibandAttack:     return p.multiband.attackMs / 1000.0f;
        case Field::multibandRelease:    return p.multiband.releaseMs / 1000.0f;
        case Field::multibandMix:        return asPercent (p.multiband.mix);
        case Field::multibandBass:       return asPercent (p.multiband.bassOptimize);
        case Field::multibandBandGain:   return p.multiband.bandGainDb[static_cast<std::size_t> (i.index)];
        case Field::multibandWarmth:     return asPercent (p.multiband.warmth);

        case Field::layerOn:             return flag (l.enabled);
        case Field::layerLevel:          return l.levelDb;
        case Field::layerPan:            return asPercent (l.pan);
        case Field::layerMute:           return flag (l.mute);
        case Field::layerSolo:           return flag (l.solo);
        case Field::keyLow:              return whole (l.keyLow);
        case Field::keyHigh:             return whole (l.keyHigh);
        case Field::oscType:             return whole (static_cast<int> (l.osc[at].source));
        case Field::oscPosition:         return asPercent (l.osc[at].position);
        case Field::oscFmFrom:           return whole (fmChoiceFor (i.index, l.osc[at].fmFrom));
        case Field::oscFm:               return asPercent (l.osc[at].fmAmount);
        case Field::filterFmFrom:        return whole (l.filterFmFrom);
        case Field::filterFm:            return asPercent (f.fmAmount);
        case Field::lfoVariation:        return asPercent (l.lfo[at].variation);
        case Field::lfoDelay:            return l.lfo[at].delaySeconds;
        case Field::lfoFadeIn:           return l.lfo[at].fadeInSeconds;
        case Field::lfoFadeOut:          return l.lfo[at].fadeOutSeconds;
        case Field::saturationType:      return whole (static_cast<int> (x.saturation));
        case Field::saturationDrive:     return asPercent (x.saturationDrive);
        case Field::saturationMix:       return asPercent (x.saturationMix);
        case Field::lowPassOn:           return flag (x.lowPassOn);
        case Field::lowPassCutoff:       return x.lowPassCutoffHz;
        case Field::lowPassResonance:    return asPercent (x.lowPassResonance);
        case Field::ringOn:              return flag (x.ringOn);
        case Field::ringFrequency:       return x.ringHz;
        case Field::ringMix:             return asPercent (x.ringMix);
        case Field::phaserOn:            return flag (x.phaserOn);
        case Field::phaserRate:          return x.phaserRateHz;
        case Field::phaserDepth:         return asPercent (x.phaserDepth);
        case Field::phaserFeedback:      return asPercent (x.phaserFeedback);
        case Field::phaserMix:           return asPercent (x.phaserMix);
        case Field::delayOn:             return flag (x.delayOn);
        case Field::delaySync:           return flag (x.delaySync);
        case Field::delayTime:           return x.delaySeconds;
        case Field::delayFeedback:       return asPercent (x.delayFeedback);
        case Field::delayMix:            return asPercent (x.delayMix);
        case Field::delayDivision:       return whole (x.delayDivision);
        case Field::delayLowCut:         return x.delayLowCutHz;
        case Field::delayHighCut:        return x.delayHighCutHz;
        case Field::delay2On:            return flag (x.delay2On);
        case Field::delay2Sync:          return flag (x.delay2Sync);
        case Field::delay2Division:      return whole (x.delay2Division);
        case Field::delay2Time:          return x.delay2Seconds;
        case Field::delay2Feedback:      return asPercent (x.delay2Feedback);
        case Field::delay2Mix:           return asPercent (x.delay2Mix);
        case Field::delay2LowCut:        return x.delay2LowCutHz;
        case Field::delay2HighCut:       return x.delay2HighCutHz;
        case Field::delay2PingPong:      return flag (x.delay2PingPong);
        case Field::delay2ModRate:       return whole (x.delay2ModDivision);
        case Field::delay2ModDepth:      return asPercent (x.delay2ModDepth);
        case Field::delay2Duck:          return asPercent (x.delay2Duck);
        case Field::reverbLowCut:        return p.reverb.lowCutHz;
        case Field::reverbHighCut:       return p.reverb.highCutHz;
        case Field::reverbEngine:        return flag (p.reverb.impulse);
        case Field::reverbImpulse:       return whole (p.reverb.impulseIndex + 1);
        case Field::chorusOn:            return flag (x.chorusOn);
        case Field::chorusMode:          return flag (x.flanger);
        case Field::chorusRate:          return x.chorusRateHz;
        case Field::chorusDepth:         return asPercent (x.chorusDepth);
        case Field::chorusFeedback:      return asPercent (x.chorusFeedback);
        case Field::chorusMix:           return asPercent (x.chorusMix);
        case Field::arpOn:               return flag (arp.on);
        case Field::arpMode:             return whole (static_cast<int> (arp.mode));
        case Field::arpRate:             return whole (arp.rate);
        case Field::arpOctaves:          return whole (arp.octaves);
        case Field::arpGate:             return asPercent (arp.gate);
        case Field::arpHold:             return flag (arp.hold);
        case Field::arpLength:           return whole (arp.length);
        case Field::arpStep:             return whole (static_cast<int> (arp.step[at]));
        case Field::reverbOn:            return flag (reverb.on);
        case Field::reverbType:          return whole (static_cast<int> (reverb.type));
        case Field::reverbDecay:         return reverb.decaySeconds;
        case Field::reverbMix:           return asPercent (reverb.mix);
        case Field::clockSource:         return whole (static_cast<int> (p.clockSource));
        case Field::internalTempo:       return p.internalTempo;
        case Field::sequencerOn:         return flag (seq.on);
        case Field::sequencerMode:       return whole (static_cast<int> (seq.mode));
        case Field::sequencerSteps:      return whole (seq.steps);
        case Field::sequencerRate:       return whole (seq.rate);
        case Field::sequencerGate:       return asPercent (seq.gateLength);
        case Field::sequencerSlew:       return seq.slewSeconds;
        case Field::sequencerKeyTranspose: return flag (seq.keyTranspose);
        case Field::stepTranspose:       return whole (seq.step[at].transpose);
        case Field::stepGate:            return flag (seq.step[at].gate);
        case Field::stepSnapshot:        return whole (seq.step[at].snapshot);
        case Field::padX:                return asPercent (p.padX);
        case Field::padY:                return asPercent (p.padY);
        case Field::tubeType:            return whole (x.tubeType);
        case Field::tubeSaturation:      return asPercent (x.tubeSaturation);
        case Field::tubeWarmth:          return asPercent (x.tubeWarmth);
        case Field::tubeColour:          return asPercent (x.tubeColour);
    }
    return 0.0f;
}
} // namespace synth::params
