# Moogy-V8 1.3 parameters

Generated 9 December 2026 from the compiled 1.3 source (`core/src/Parameters.cpp`). 821 parameters, 792 of them saved in presets. The machine-readable list, with every field below plus generator hints, is `parameters.json`.

## How to read this

- **ID** is permanent: hosts, sessions and presets use it. Values in preset files are plain values (Hz, s, %, dB), and choices are written as the *stored* name (shown in brackets).
- **Map** is how the host's 0..1 position becomes the value: `lin` linear, `log` logarithmic (`min*(max/min)^n`), `cub` cubic (`max*n^3`, range starts at 0), `step` whole steps.
- **P** = saved in presets. The output level, clock source, internal tempo and the 26 multiband controls belong to the project, not the preset.
- **W** = suggested generator weight (0 to 1). **Safe** = the limits the plug-in's own randomizer keeps to.
- Layers 2 and 3 have exactly the same controls as layer 1, with `l2_` and `l3_` in place of `l1_`. Layer 1 is listed in full; layers 2 and 3 are summarised.

## Count by section

| Section | Parameters |
|---|---|
| Arpeggiator | 69 |
| Clock | 2 |
| Effects | 120 |
| Envelopes | 54 |
| Filters | 45 |
| LFOs | 96 |
| Layers | 21 |
| Mixer | 15 |
| Modulation | 192 |
| Oscillators | 51 |
| Output | 1 |
| Output multiband | 26 |
| Play | 2 |
| Reverb | 8 |
| Sequencer | 55 |
| Tube | 12 |
| Voice | 16 |
| Wave/FM | 36 |

Retired IDs (never reused, ignored on load): `global_limiter_ceiling`, `global_limiter_release`, and per layer `pattern_on/type/division/depth/res/mix`, `tracker_on/wave/interval/mix`.

## Layer 1 (242 parameters; layers 2 and 3 repeat these)

### Oscillators

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 0 | `l1_osc1_wave` | L1 Osc 1 Wave | choice | 0..2 | 1 (saw) |  | step | 0=Triangle (triangle), 1=Saw (saw), 2=Pulse (pulse) | yes | 0.8 |  |
| 1 | `l1_osc2_wave` | L1 Osc 2 Wave | choice | 0..2 | 1 (saw) |  | step | 0=Triangle (triangle), 1=Saw (saw), 2=Pulse (pulse) | yes | 0.8 |  |
| 2 | `l1_osc3_wave` | L1 Osc 3 Wave | choice | 0..2 | 1 (saw) |  | step | 0=Triangle (triangle), 1=Saw (saw), 2=Pulse (pulse) | yes | 0.8 |  |
| 3 | `l1_osc1_octave` | L1 Osc 1 Octave | choice | 0..4 | 2 (8) |  | step | 0=32' (32), 1=16' (16), 2=8' (8), 3=4' (4), 4=2' (2) | yes | 0.6 |  |
| 4 | `l1_osc2_octave` | L1 Osc 2 Octave | choice | 0..4 | 2 (8) |  | step | 0=32' (32), 1=16' (16), 2=8' (8), 3=4' (4), 4=2' (2) | yes | 0.6 |  |
| 5 | `l1_osc3_octave` | L1 Osc 3 Octave | choice | 0..4 | 2 (8) |  | step | 0=32' (32), 1=16' (16), 2=8' (8), 3=4' (4), 4=2' (2) | yes | 0.6 |  |
| 6 | `l1_osc1_freq` | L1 Osc 1 Frequency | float | -7..7 | 0 | st | lin |  | yes | 0.3 |  |
| 7 | `l1_osc2_freq` | L1 Osc 2 Frequency | float | -7..7 | 0 | st | lin |  | yes | 0.3 |  |
| 8 | `l1_osc3_freq` | L1 Osc 3 Frequency | float | -7..7 | 0 | st | lin |  | yes | 0.3 |  |
| 9 | `l1_osc1_shape` | L1 Osc 1 Shape | float | 0..100 | 0 | % | lin |  | yes | 0.6 |  |
| 10 | `l1_osc2_shape` | L1 Osc 2 Shape | float | 0..100 | 0 | % | lin |  | yes | 0.6 |  |
| 11 | `l1_osc3_shape` | L1 Osc 3 Shape | float | 0..100 | 0 | % | lin |  | yes | 0.6 |  |
| 12 | `l1_osc1_width` | L1 Osc 1 Pulse Width | float | 5..95 | 50 | % | lin |  | yes | 0.6 |  |
| 13 | `l1_osc2_width` | L1 Osc 2 Pulse Width | float | 5..95 | 50 | % | lin |  | yes | 0.6 |  |
| 14 | `l1_osc3_width` | L1 Osc 3 Pulse Width | float | 5..95 | 50 | % | lin |  | yes | 0.6 |  |
| 15 | `l1_osc2_sync` | L1 Osc 2 Sync | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.3 |  |
| 16 | `l1_osc3_sync` | L1 Osc 3 Sync | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.3 |  |

### Mixer

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 17 | `l1_osc1_level` | L1 Osc 1 Level | float | 0..100 | 70 | % | lin |  | yes | 0.7 |  |
| 18 | `l1_osc2_level` | L1 Osc 2 Level | float | 0..100 | 0 | % | lin |  | yes | 0.7 |  |
| 19 | `l1_osc3_level` | L1 Osc 3 Level | float | 0..100 | 0 | % | lin |  | yes | 0.7 |  |
| 20 | `l1_noise_level` | L1 Noise Level | float | 0..100 | 0 | % | lin |  | yes | 0.3 |  |
| 21 | `l1_mix_drive` | L1 Mixer Drive | float | 0..100 | 0 | % | lin |  | yes | 0.5 |  |

### Wave/FM

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 146 | `l1_osc1_type` | L1 Osc 1 Type | choice | 0..2 | 0 (analog) |  | step | 0=Analog (analog), 1=Drawn (drawn), 2=Wavetable (wavetable) | yes | 0.3 |  |
| 147 | `l1_osc2_type` | L1 Osc 2 Type | choice | 0..2 | 0 (analog) |  | step | 0=Analog (analog), 1=Drawn (drawn), 2=Wavetable (wavetable) | yes | 0.3 |  |
| 148 | `l1_osc3_type` | L1 Osc 3 Type | choice | 0..2 | 0 (analog) |  | step | 0=Analog (analog), 1=Drawn (drawn), 2=Wavetable (wavetable) | yes | 0.3 |  |
| 149 | `l1_osc1_position` | L1 Osc 1 Table Position | float | 0..100 | 0 | % | lin |  | yes | 0.4 |  |
| 150 | `l1_osc2_position` | L1 Osc 2 Table Position | float | 0..100 | 0 | % | lin |  | yes | 0.4 |  |
| 151 | `l1_osc3_position` | L1 Osc 3 Table Position | float | 0..100 | 0 | % | lin |  | yes | 0.4 |  |
| 152 | `l1_osc1_fm_from` | L1 Osc 1 FM Source | choice | 0..2 | 0 (off) |  | step | 0=Off (off), 1=Osc 2 (osc2), 2=Osc 3 (osc3) | yes | 0.3 |  |
| 153 | `l1_osc2_fm_from` | L1 Osc 2 FM Source | choice | 0..2 | 0 (off) |  | step | 0=Off (off), 1=Osc 1 (osc1), 2=Osc 3 (osc3) | yes | 0.3 |  |
| 154 | `l1_osc3_fm_from` | L1 Osc 3 FM Source | choice | 0..2 | 0 (off) |  | step | 0=Off (off), 1=Osc 1 (osc1), 2=Osc 2 (osc2) | yes | 0.3 |  |
| 155 | `l1_osc1_fm` | L1 Osc 1 FM Amount | float | 0..100 | 0 | % | lin |  | yes | 0.4 |  |
| 156 | `l1_osc2_fm` | L1 Osc 2 FM Amount | float | 0..100 | 0 | % | lin |  | yes | 0.4 |  |
| 157 | `l1_osc3_fm` | L1 Osc 3 FM Amount | float | 0..100 | 0 | % | lin |  | yes | 0.4 |  |

### Filters

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 22 | `l1_svf_on` | L1 SVF On | bool | 0..1 | 1 (on) |  | step | 0=Off (off), 1=On (on) | yes | 0.5 |  |
| 23 | `l1_ladder_on` | L1 Ladder On | bool | 0..1 | 1 (on) |  | step | 0=Off (off), 1=On (on) | yes | 0.5 |  |
| 24 | `l1_svf_mode` | L1 SVF Mode | choice | 0..3 | 0 (lowpass) |  | step | 0=Low-pass (lowpass), 1=High-pass (highpass), 2=Band-pass (bandpass), 3=Notch (notch) | yes | 0.5 |  |
| 25 | `l1_svf_cutoff` | L1 SVF Cutoff | float | 20..20000 | 20000 | Hz | log |  | yes | 1.0 | 200..20000; SVF: low-pass/notch >= 200 Hz; high-pass <= 1000 Hz (no lower limit); band-pass 200..4000 Hz |
| 26 | `l1_ladder_cutoff` | L1 Ladder Cutoff | float | 20..20000 | 20000 | Hz | log |  | yes | 1.0 | 200..20000 |
| 27 | `l1_svf_res` | L1 SVF Resonance | float | 0..100 | 0 | % | lin |  | yes | 0.9 | 0..85 |
| 28 | `l1_ladder_res` | L1 Ladder Resonance | float | 0..100 | 0 | % | lin |  | yes | 0.9 | 0..85 |
| 29 | `l1_svf_keytrack` | L1 SVF Key Tracking | float | 0..200 | 0 | % | lin |  | yes | 0.4 |  |
| 30 | `l1_ladder_keytrack` | L1 Ladder Key Tracking | float | 0..200 | 0 | % | lin |  | yes | 0.4 |  |
| 31 | `l1_svf_env2` | L1 SVF Env 2 Amount | float | -100..100 | 0 | % | lin |  | yes | 0.8 | -5..100 |
| 32 | `l1_ladder_env2` | L1 Ladder Env 2 Amount | float | -100..100 | 0 | % | lin |  | yes | 0.8 | -5..100 |
| 33 | `l1_filter_routing` | L1 Filter Routing | choice | 0..1 | 0 (series) |  | step | 0=Series (series), 1=Parallel (parallel) | yes | 0.3 |  |
| 158 | `l1_filter_fm_from` | L1 Filter FM Source | choice | 0..3 | 0 (off) |  | step | 0=Off (off), 1=Osc 1 (osc1), 2=Osc 2 (osc2), 3=Osc 3 (osc3) | yes | 0.2 |  |
| 159 | `l1_svf_fm` | L1 SVF FM Amount | float | 0..100 | 0 | % | lin |  | yes | 0.3 |  |
| 160 | `l1_ladder_fm` | L1 Ladder FM Amount | float | 0..100 | 0 | % | lin |  | yes | 0.3 |  |

### Envelopes

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 34 | `l1_env1_delay` | L1 Env 1 Delay | float | 0..20 | 0 | s | cub |  | yes | 0.1 |  |
| 35 | `l1_env1_hold` | L1 Env 1 Hold | float | 0..20 | 0 | s | cub |  | yes | 0.1 | 0..2 |
| 36 | `l1_env2_delay` | L1 Env 2 Delay | float | 0..20 | 0 | s | cub |  | yes | 0.1 |  |
| 37 | `l1_env2_hold` | L1 Env 2 Hold | float | 0..20 | 0 | s | cub |  | yes | 0.1 | 0..4 |
| 38 | `l1_env3_delay` | L1 Env 3 Delay | float | 0..20 | 0 | s | cub |  | yes | 0.04 |  |
| 39 | `l1_env3_hold` | L1 Env 3 Hold | float | 0..20 | 0 | s | cub |  | yes | 0.04 | 0..4 |
| 40 | `l1_env1_attack` | L1 Env 1 Attack | float | 0.001..20 | 0.005 | s | log |  | yes | 0.7 | 0.001..2 |
| 41 | `l1_env2_attack` | L1 Env 2 Attack | float | 0.001..20 | 0.005 | s | log |  | yes | 0.7 | 0.001..4 |
| 42 | `l1_env3_attack` | L1 Env 3 Attack | float | 0.001..20 | 0.005 | s | log |  | yes | 0.28 | 0.001..4 |
| 43 | `l1_env1_decay` | L1 Env 1 Decay | float | 0.001..20 | 0.3 | s | log |  | yes | 0.7 | 0.1..20 |
| 44 | `l1_env2_decay` | L1 Env 2 Decay | float | 0.001..20 | 0.3 | s | log |  | yes | 0.7 |  |
| 45 | `l1_env3_decay` | L1 Env 3 Decay | float | 0.001..20 | 0.3 | s | log |  | yes | 0.28 |  |
| 46 | `l1_env1_sustain` | L1 Env 1 Sustain | float | 0..100 | 70 | % | lin |  | yes | 0.7 |  |
| 47 | `l1_env2_sustain` | L1 Env 2 Sustain | float | 0..100 | 70 | % | lin |  | yes | 0.7 |  |
| 48 | `l1_env3_sustain` | L1 Env 3 Sustain | float | 0..100 | 70 | % | lin |  | yes | 0.28 |  |
| 49 | `l1_env1_release` | L1 Env 1 Release | float | 0.001..20 | 0.2 | s | log |  | yes | 0.7 | 0.001..4 |
| 50 | `l1_env2_release` | L1 Env 2 Release | float | 0.001..20 | 0.2 | s | log |  | yes | 0.7 | 0.001..8 |
| 51 | `l1_env3_release` | L1 Env 3 Release | float | 0.001..20 | 0.2 | s | log |  | yes | 0.28 | 0.001..8 |

### LFOs

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 53 | `l1_lfo1_wave` | L1 LFO 1 Wave | choice | 0..5 | 0 (sine) |  | step | 0=Sine (sine), 1=Triangle (triangle), 2=Saw (saw), 3=Ramp (ramp), 4=Square (square), 5=Sample and hold (samplehold) | yes | 0.3 |  |
| 54 | `l1_lfo2_wave` | L1 LFO 2 Wave | choice | 0..5 | 0 (sine) |  | step | 0=Sine (sine), 1=Triangle (triangle), 2=Saw (saw), 3=Ramp (ramp), 4=Square (square), 5=Sample and hold (samplehold) | yes | 0.3 |  |
| 55 | `l1_lfo3_wave` | L1 LFO 3 Wave | choice | 0..5 | 0 (sine) |  | step | 0=Sine (sine), 1=Triangle (triangle), 2=Saw (saw), 3=Ramp (ramp), 4=Square (square), 5=Sample and hold (samplehold) | yes | 0.3 |  |
| 56 | `l1_lfo4_wave` | L1 LFO 4 Wave | choice | 0..5 | 0 (sine) |  | step | 0=Sine (sine), 1=Triangle (triangle), 2=Saw (saw), 3=Ramp (ramp), 4=Square (square), 5=Sample and hold (samplehold) | yes | 0.3 |  |
| 57 | `l1_lfo1_rate` | L1 LFO 1 Rate | float | 0.01..1000 | 2 | Hz | log |  | yes | 0.4 |  |
| 58 | `l1_lfo2_rate` | L1 LFO 2 Rate | float | 0.01..1000 | 2 | Hz | log |  | yes | 0.4 |  |
| 59 | `l1_lfo3_rate` | L1 LFO 3 Rate | float | 0.01..1000 | 2 | Hz | log |  | yes | 0.4 |  |
| 60 | `l1_lfo4_rate` | L1 LFO 4 Rate | float | 0.01..1000 | 2 | Hz | log |  | yes | 0.4 |  |
| 61 | `l1_lfo1_sync` | L1 LFO 1 Sync | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.2 |  |
| 62 | `l1_lfo2_sync` | L1 LFO 2 Sync | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.2 |  |
| 63 | `l1_lfo3_sync` | L1 LFO 3 Sync | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.2 |  |
| 64 | `l1_lfo4_sync` | L1 LFO 4 Sync | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.2 |  |
| 65 | `l1_lfo1_division` | L1 LFO 1 Length | choice | 0..19 | 5 (1/4) |  | step | 0=8 bars (8bar), 1=4 bars (4bar), 2=2 bars (2bar), 3=1 bar (1bar), 4=1/2 (1/2), 5=1/4 (1/4), 6=1/8 (1/8), 7=1/16 (1/16), 8=1/32 (1/32), 9=1/64 (1/64), 10=1/2 dotted (1/2d), 11=1/4 dotted (1/4d), 12=1/8 dotted (1/8d), 13=1/16 dotted (1/16d), 14=1/32 dotted (1/32d), 15=1/2 triplet (1/2t), 16=1/4 triplet (1/4t), 17=1/8 triplet (1/8t), 18=1/16 triplet (1/16t), 19=1/32 triplet (1/32t) | yes | 0.3 |  |
| 66 | `l1_lfo2_division` | L1 LFO 2 Length | choice | 0..19 | 5 (1/4) |  | step | 0=8 bars (8bar), 1=4 bars (4bar), 2=2 bars (2bar), 3=1 bar (1bar), 4=1/2 (1/2), 5=1/4 (1/4), 6=1/8 (1/8), 7=1/16 (1/16), 8=1/32 (1/32), 9=1/64 (1/64), 10=1/2 dotted (1/2d), 11=1/4 dotted (1/4d), 12=1/8 dotted (1/8d), 13=1/16 dotted (1/16d), 14=1/32 dotted (1/32d), 15=1/2 triplet (1/2t), 16=1/4 triplet (1/4t), 17=1/8 triplet (1/8t), 18=1/16 triplet (1/16t), 19=1/32 triplet (1/32t) | yes | 0.3 |  |
| 67 | `l1_lfo3_division` | L1 LFO 3 Length | choice | 0..19 | 5 (1/4) |  | step | 0=8 bars (8bar), 1=4 bars (4bar), 2=2 bars (2bar), 3=1 bar (1bar), 4=1/2 (1/2), 5=1/4 (1/4), 6=1/8 (1/8), 7=1/16 (1/16), 8=1/32 (1/32), 9=1/64 (1/64), 10=1/2 dotted (1/2d), 11=1/4 dotted (1/4d), 12=1/8 dotted (1/8d), 13=1/16 dotted (1/16d), 14=1/32 dotted (1/32d), 15=1/2 triplet (1/2t), 16=1/4 triplet (1/4t), 17=1/8 triplet (1/8t), 18=1/16 triplet (1/16t), 19=1/32 triplet (1/32t) | yes | 0.3 |  |
| 68 | `l1_lfo4_division` | L1 LFO 4 Length | choice | 0..19 | 5 (1/4) |  | step | 0=8 bars (8bar), 1=4 bars (4bar), 2=2 bars (2bar), 3=1 bar (1bar), 4=1/2 (1/2), 5=1/4 (1/4), 6=1/8 (1/8), 7=1/16 (1/16), 8=1/32 (1/32), 9=1/64 (1/64), 10=1/2 dotted (1/2d), 11=1/4 dotted (1/4d), 12=1/8 dotted (1/8d), 13=1/16 dotted (1/16d), 14=1/32 dotted (1/32d), 15=1/2 triplet (1/2t), 16=1/4 triplet (1/4t), 17=1/8 triplet (1/8t), 18=1/16 triplet (1/16t), 19=1/32 triplet (1/32t) | yes | 0.3 |  |
| 161 | `l1_lfo1_variation` | L1 LFO 1 Variation | float | 0..100 | 0 | % | lin |  | yes | 0.2 |  |
| 162 | `l1_lfo2_variation` | L1 LFO 2 Variation | float | 0..100 | 0 | % | lin |  | yes | 0.2 |  |
| 163 | `l1_lfo3_variation` | L1 LFO 3 Variation | float | 0..100 | 0 | % | lin |  | yes | 0.2 |  |
| 164 | `l1_lfo4_variation` | L1 LFO 4 Variation | float | 0..100 | 0 | % | lin |  | yes | 0.2 |  |
| 165 | `l1_lfo1_delay` | L1 LFO 1 Delay | float | 0..10 | 0 | s | cub |  | yes | 0.1 |  |
| 166 | `l1_lfo2_delay` | L1 LFO 2 Delay | float | 0..10 | 0 | s | cub |  | yes | 0.1 |  |
| 167 | `l1_lfo3_delay` | L1 LFO 3 Delay | float | 0..10 | 0 | s | cub |  | yes | 0.1 |  |
| 168 | `l1_lfo4_delay` | L1 LFO 4 Delay | float | 0..10 | 0 | s | cub |  | yes | 0.1 |  |
| 169 | `l1_lfo1_fade_in` | L1 LFO 1 Fade In | float | 0..10 | 0 | s | cub |  | yes | 0.1 |  |
| 170 | `l1_lfo2_fade_in` | L1 LFO 2 Fade In | float | 0..10 | 0 | s | cub |  | yes | 0.1 |  |
| 171 | `l1_lfo3_fade_in` | L1 LFO 3 Fade In | float | 0..10 | 0 | s | cub |  | yes | 0.1 |  |
| 172 | `l1_lfo4_fade_in` | L1 LFO 4 Fade In | float | 0..10 | 0 | s | cub |  | yes | 0.1 |  |
| 173 | `l1_lfo1_fade_out` | L1 LFO 1 Fade Out | float | 0..10 | 0 | s | cub |  | yes | 0.1 |  |
| 174 | `l1_lfo2_fade_out` | L1 LFO 2 Fade Out | float | 0..10 | 0 | s | cub |  | yes | 0.1 |  |
| 175 | `l1_lfo3_fade_out` | L1 LFO 3 Fade Out | float | 0..10 | 0 | s | cub |  | yes | 0.1 |  |
| 176 | `l1_lfo4_fade_out` | L1 LFO 4 Fade Out | float | 0..10 | 0 | s | cub |  | yes | 0.1 |  |

### Voice

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 52 | `l1_velocity_sens` | L1 Velocity Sensitivity | float | 0..100 | 50 | % | lin |  | yes | 0.3 |  |
| 69 | `l1_voice_mode` | L1 Voice Mode | choice | 0..2 | 0 (poly) |  | step | 0=Poly (poly), 1=Mono (mono), 2=Legato (legato) | yes | 0.3 |  |
| 70 | `l1_unison` | L1 Unison | int | 1..8 | 1 | voices | step |  | yes | 0.4 |  |
| 71 | `l1_detune` | L1 Unison Detune | float | 0..100 | 10 | ct | lin |  | yes | 0.4 |  |
| 72 | `l1_glide` | L1 Glide | float | 0..10 | 0 | s | cub |  | yes | 0.2 |  |

### Tube

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 737 | `l1_tube_type` | L1 Tube Voicing | choice | 0..20 | 0 (off) |  | step | 0=Off (off), 1=Clean (clean), 2=Subtle (subtle), 3=Warm (warm), 4=Tube ECC83 (ecc83), 5=Russian Tube (russian), 6=NOS Tube (nos), 7=Tube ECC81 (ecc81), 8=Tube ECC82 (ecc82), 9=Tube ECC88 (ecc88), 10=Pentode EF86 (ef86), 11=Power EL34 (el34), 12=Power EL84 (el84), 13=Power 6L6 (6l6), 14=Power 6V6 (6v6), 15=Power KT88 (kt88), 16=Single 300B (300b), 17=Single 2A3 (2a3), 18=Push-Pull (pushpull), 19=Starved Plate (starved), 20=Triple Stage (triplestage) | yes | 0.4 |  |
| 738 | `l1_tube_saturation` | L1 Tube Saturation | float | 0..200 | 100 | % | lin |  | yes | 0.4 |  |
| 739 | `l1_tube_warmth` | L1 Tube Warmth | float | 0..100 | 0 | % | lin |  | yes | 0.4 |  |
| 740 | `l1_tube_colour` | L1 Tube Colour | float | -100..100 | 0 | % (LO/HI) | lin |  | yes | 0.4 |  |

### Effects

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 177 | `l1_sat_type` | L1 Saturation Type | choice | 0..2 | 0 (off) |  | step | 0=Off (off), 1=Valve (valve), 2=Transformer (transformer) | yes | 0.4 |  |
| 178 | `l1_sat_drive` | L1 Saturation Drive | float | 0..100 | 30 | % | lin |  | yes | 0.5 |  |
| 179 | `l1_sat_mix` | L1 Saturation Mix | float | 0..100 | 100 | % | lin |  | yes | 0.4 |  |
| 180 | `l1_fxlp_on` | L1 Effect Low-pass On | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.3 |  |
| 181 | `l1_fxlp_cutoff` | L1 Effect Low-pass Cutoff | float | 20..20000 | 20000 | Hz | log |  | yes | 0.5 | 500..20000 |
| 182 | `l1_fxlp_res` | L1 Effect Low-pass Resonance | float | 0..100 | 0 | % | lin |  | yes | 0.4 | 0..85 |
| 183 | `l1_ring_on` | L1 Ring Modulator On | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.15 |  |
| 184 | `l1_ring_freq` | L1 Ring Frequency | float | 1..5000 | 200 | Hz | log |  | yes | 0.4 |  |
| 185 | `l1_ring_mix` | L1 Ring Mix | float | 0..100 | 50 | % | lin |  | yes | 0.4 | 0..75 |
| 186 | `l1_phaser_on` | L1 Phaser On | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.3 |  |
| 187 | `l1_phaser_rate` | L1 Phaser Rate | float | 0.02..10 | 0.5 | Hz | log |  | yes | 0.4 |  |
| 188 | `l1_phaser_depth` | L1 Phaser Depth | float | 0..100 | 50 | % | lin |  | yes | 0.4 |  |
| 189 | `l1_phaser_feedback` | L1 Phaser Feedback | float | -90..90 | 30 | % | lin |  | yes | 0.4 | -70..70 |
| 190 | `l1_phaser_mix` | L1 Phaser Mix | float | 0..100 | 50 | % | lin |  | yes | 0.4 |  |
| 191 | `l1_delay_on` | L1 Delay On | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.4 |  |
| 192 | `l1_delay_sync` | L1 Delay Sync | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.3 |  |
| 193 | `l1_delay_time` | L1 Delay Time | float | 0.001..2 | 0.375 | s | log |  | yes | 0.4 |  |
| 194 | `l1_delay_feedback` | L1 Delay Feedback | float | 0..95 | 30 | % | lin |  | yes | 0.4 | 0..70 |
| 195 | `l1_delay_mix` | L1 Delay Mix | float | 0..100 | 25 | % | lin |  | yes | 0.4 | 0..70 |
| 196 | `l1_delay_division` | L1 Delay Length | choice | 0..19 | 6 (1/8) |  | step | 0=8 bars (8bar), 1=4 bars (4bar), 2=2 bars (2bar), 3=1 bar (1bar), 4=1/2 (1/2), 5=1/4 (1/4), 6=1/8 (1/8), 7=1/16 (1/16), 8=1/32 (1/32), 9=1/64 (1/64), 10=1/2 dotted (1/2d), 11=1/4 dotted (1/4d), 12=1/8 dotted (1/8d), 13=1/16 dotted (1/16d), 14=1/32 dotted (1/32d), 15=1/2 triplet (1/2t), 16=1/4 triplet (1/4t), 17=1/8 triplet (1/8t), 18=1/16 triplet (1/16t), 19=1/32 triplet (1/32t) | yes | 0.4 |  |
| 197 | `l1_chorus_on` | L1 Chorus On | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.4 |  |
| 198 | `l1_chorus_mode` | L1 Chorus Mode | choice | 0..1 | 0 (chorus) |  | step | 0=Chorus (chorus), 1=Flanger (flanger) | yes | 0.3 |  |
| 199 | `l1_chorus_rate` | L1 Chorus Rate | float | 0.05..5 | 0.8 | Hz | log |  | yes | 0.4 |  |
| 200 | `l1_chorus_depth` | L1 Chorus Depth | float | 0..100 | 50 | % | lin |  | yes | 0.4 |  |
| 201 | `l1_chorus_feedback` | L1 Chorus Feedback | float | -90..90 | 0 | % | lin |  | yes | 0.3 | -70..70 |
| 202 | `l1_chorus_mix` | L1 Chorus Mix | float | 0..100 | 50 | % | lin |  | yes | 0.4 |  |
| 775 | `l1_delay_lowcut` | L1 Delay Low Cut | float | 20..2000 | 20 | Hz | log |  | yes | 0.3 |  |
| 776 | `l1_delay_highcut` | L1 Delay High Cut | float | 1000..20000 | 20000 | Hz | log |  | yes | 0.3 |  |
| 777 | `l1_delay2_on` | L1 Delay 2 On | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.3 |  |
| 778 | `l1_delay2_sync` | L1 Delay 2 Sync | bool | 0..1 | 1 (on) |  | step | 0=Off (off), 1=On (on) | yes | 0.2 |  |
| 779 | `l1_delay2_division` | L1 Delay 2 Length | choice | 0..15 | 8 (1/8d) |  | step | 0=1 bar (1bar), 1=1/2 (1/2), 2=1/4 (1/4), 3=1/8 (1/8), 4=1/16 (1/16), 5=1/32 (1/32), 6=1/2 dotted (1/2d), 7=1/4 dotted (1/4d), 8=1/8 dotted (1/8d), 9=1/16 dotted (1/16d), 10=1/32 dotted (1/32d), 11=1/2 triplet (1/2t), 12=1/4 triplet (1/4t), 13=1/8 triplet (1/8t), 14=1/16 triplet (1/16t), 15=1/32 triplet (1/32t) | yes | 0.4 |  |
| 780 | `l1_delay2_time` | L1 Delay 2 Time | float | 0.001..4 | 0.3 | s | log |  | yes | 0.4 |  |
| 781 | `l1_delay2_feedback` | L1 Delay 2 Feedback | float | 0..95 | 35 | % | lin |  | yes | 0.4 | 0..70 |
| 782 | `l1_delay2_mix` | L1 Delay 2 Mix | float | 0..100 | 25 | % | lin |  | yes | 0.4 | 0..70 |
| 783 | `l1_delay2_lowcut` | L1 Delay 2 Low Cut | float | 20..2000 | 20 | Hz | log |  | yes | 0.3 |  |
| 784 | `l1_delay2_highcut` | L1 Delay 2 High Cut | float | 1000..20000 | 20000 | Hz | log |  | yes | 0.3 |  |
| 785 | `l1_delay2_pingpong` | L1 Delay 2 Ping-Pong | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.3 |  |
| 786 | `l1_delay2_mod_rate` | L1 Delay 2 Modulation Length | choice | 0..19 | 3 (1bar) |  | step | 0=8 bars (8bar), 1=4 bars (4bar), 2=2 bars (2bar), 3=1 bar (1bar), 4=1/2 (1/2), 5=1/4 (1/4), 6=1/8 (1/8), 7=1/16 (1/16), 8=1/32 (1/32), 9=1/64 (1/64), 10=1/2 dotted (1/2d), 11=1/4 dotted (1/4d), 12=1/8 dotted (1/8d), 13=1/16 dotted (1/16d), 14=1/32 dotted (1/32d), 15=1/2 triplet (1/2t), 16=1/4 triplet (1/4t), 17=1/8 triplet (1/8t), 18=1/16 triplet (1/16t), 19=1/32 triplet (1/32t) | yes | 0.3 |  |
| 787 | `l1_delay2_mod_depth` | L1 Delay 2 Modulation Depth | float | 0..100 | 0 | % | lin |  | yes | 0.3 |  |
| 788 | `l1_delay2_duck` | L1 Delay 2 Ducking | float | 0..100 | 0 | % | lin |  | yes | 0.3 |  |

### Arpeggiator

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 203 | `l1_arp_on` | L1 Arpeggiator On | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.1 |  |
| 204 | `l1_arp_mode` | L1 Arpeggiator Mode | choice | 0..5 | 0 (up) |  | step | 0=Up (up), 1=Down (down), 2=Up and down (updown), 3=As played (asplayed), 4=Random (random), 5=Chord (chord) | yes | 0.3 |  |
| 205 | `l1_arp_rate` | L1 Arpeggiator Rate | choice | 0..6 | 4 (1/16) |  | step | 0=1/4 (1/4), 1=1/4 triplet (1/4t), 2=1/8 (1/8), 3=1/8 triplet (1/8t), 4=1/16 (1/16), 5=1/16 triplet (1/16t), 6=1/32 (1/32) | yes | 0.3 |  |
| 206 | `l1_arp_octaves` | L1 Arpeggiator Octaves | int | 1..4 | 1 |  | step |  | yes | 0.3 |  |
| 207 | `l1_arp_gate` | L1 Arpeggiator Gate | float | 5..100 | 50 | % | lin |  | yes | 0.3 |  |
| 208 | `l1_arp_hold` | L1 Arpeggiator Hold | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.0 |  |
| 209 | `l1_arp_length` | L1 Arpeggiator Lane Length | int | 1..16 | 16 |  | step |  | yes | 0.2 |  |

Plus 16 step controls `l1_arp_step01` .. `l1_arp_step16`: choice, 0=Play (play), 1=Rest (rest), 2=Tie (tie), 3=Ratchet 2 (ratchet2), 4=Ratchet 3 (ratchet3), 5=Ratchet 4 (ratchet4), default 0 (play), in preset.

### Layers

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 139 | `l1_on` | L1 On | bool | 0..1 | 1 (on) |  | step | 0=Off (off), 1=On (on) | yes | 0.2 |  |
| 140 | `l1_level` | L1 Level | float | -60..6 | 0 | dB | lin |  | yes | 0.3 |  |
| 141 | `l1_pan` | L1 Pan | float | -100..100 | 0 | % | lin |  | yes | 0.3 |  |
| 142 | `l1_mute` | L1 Mute | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.0 |  |
| 143 | `l1_solo` | L1 Solo | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.0 |  |
| 144 | `l1_key_low` | L1 Lowest Key | int | 0..127 | 0 | MIDI note | step |  | yes | 0.05 |  |
| 145 | `l1_key_high` | L1 Highest Key | int | 0..127 | 127 | MIDI note | step |  | yes | 0.05 |  |

### Modulation

64 route depth controls per layer: `l1_route01_depth` .. `l1_route64_depth`, -100..100 %, default 0, linear, in preset. A depth does nothing unless the route itself (source, destination, via) is set in the preset's `<Routes>` element. Randomizer safe range -60..60 when the route goes to a filter cutoff.

## Layers 2 and 3

- Layer 2: 242 parameters, IDs `l2_...` (indexes 226..802, not contiguous). Same ranges, mappings and choices as layer 1. Defaults that differ from layer 1: `l2_on` = 0.
- Layer 3: 242 parameters, IDs `l3_...` (indexes 450..816, not contiguous). Same ranges, mappings and choices as layer 1. Defaults that differ from layer 1: `l3_on` = 0.

## Global

### Voice

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 137 | `global_bend_range` | Pitch Bend Range | int | 0..24 | 2 | st | step |  | yes | 0.0 |  |

### Output

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 138 | `global_output_level` | Output Level | float | -60..6 | 0 | dB | lin |  | no | 0.0 |  |

### Reverb

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 674 | `global_reverb_on` | Reverb On | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.5 |  |
| 675 | `global_reverb_type` | Reverb Type | choice | 0..4 | 0 (room) |  | step | 0=Room (room), 1=Hall (hall), 2=Plate (plate), 3=Shimmer (shimmer), 4=Space (space) | yes | 0.5 |  |
| 676 | `global_reverb_decay` | Reverb Decay | float | 0.1..30 | 2 | s | log |  | yes | 0.5 | 0.1..8 |
| 677 | `global_reverb_mix` | Reverb Mix | float | 0..100 | 20 | % | lin |  | yes | 0.5 | 0..60 |
| 817 | `global_reverb_lowcut` | Reverb Low Cut | float | 20..2000 | 20 | Hz | log |  | yes | 0.3 |  |
| 818 | `global_reverb_highcut` | Reverb High Cut | float | 1000..20000 | 20000 | Hz | log |  | yes | 0.3 |  |
| 819 | `global_reverb_engine` | Reverb Engine | choice | 0..1 | 0 (algorithmic) |  | step | 0=Algorithmic (algorithmic), 1=IR (ir) | yes | 0.0 |  |
| 820 | `global_reverb_ir` | Reverb IR | int | 1..120 | 1 |  | step |  | yes | 0.0 |  |

### Clock

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 678 | `global_clock_source` | Clock Source | choice | 0..3 | 0 (host) |  | step | 0=Host (host), 1=Auto (auto), 2=MIDI clock (midi), 3=Internal (internal) | no | 0.0 |  |
| 679 | `global_tempo` | Internal Tempo | float | 20..300 | 120 | BPM | lin |  | no | 0.0 |  |

### Sequencer

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 680 | `global_seq_on` | Sequencer On | bool | 0..1 | 0 (off) |  | step | 0=Off (off), 1=On (on) | yes | 0.0 |  |
| 681 | `global_seq_mode` | Sequencer Mode | choice | 0..1 | 0 (notes) |  | step | 0=Notes (notes), 1=Gate arpeggiator (gatearp) | yes | 0.1 |  |
| 682 | `global_seq_steps` | Sequencer Steps | int | 1..16 | 16 |  | step |  | yes | 0.1 |  |
| 683 | `global_seq_rate` | Sequencer Rate | choice | 0..6 | 4 (1/16) |  | step | 0=1/4 (1/4), 1=1/4 triplet (1/4t), 2=1/8 (1/8), 3=1/8 triplet (1/8t), 4=1/16 (1/16), 5=1/16 triplet (1/16t), 6=1/32 (1/32) | yes | 0.1 |  |
| 684 | `global_seq_gate` | Sequencer Gate | float | 5..100 | 50 | % | lin |  | yes | 0.1 |  |
| 685 | `global_seq_slew` | Sequencer Snapshot Slew | float | 0..2 | 0.05 | s | cub |  | yes | 0.1 |  |
| 686 | `global_seq_key_transpose` | Sequencer Key Transpose | bool | 0..1 | 1 (on) |  | step | 0=Off (off), 1=On (on) | yes | 0.0 |  |

Plus 16 steps, three controls each (`global_seq_step01_transpose` .. `global_seq_step16_snapshot`): transpose -24..24 st (default 0, step), gate Off/On (default On), snapshot None/Snapshot 1..4 (stored none,1..4; default None). All in preset.

### Play

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 735 | `global_xy_x` | XY Pad X | float | -100..100 | 0 | % | lin |  | yes | 0.0 |  |
| 736 | `global_xy_y` | XY Pad Y | float | -100..100 | 0 | % | lin |  | yes | 0.0 |  |

### Output multiband

| # | ID | Name | Type | Range | Default | Unit | Map | Choices | P | W | Safe |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 749 | `global_mb_on` | Multiband On | bool | 0..1 | 1 (on) |  | step | 0=Off (off), 1=On (on) | no | 0.0 |  |
| 750 | `global_mb_mode` | Multiband Mode | choice | 0..1 | 0 (auto) |  | step | 0=Auto (auto), 1=Manual (manual) | no | 0.0 |  |
| 751 | `global_mb_threshold` | Multiband Threshold | float | -30..0 | -9 | dB | lin |  | no | 0.0 |  |
| 752 | `global_mb_ratio` | Multiband Ratio | float | 1..30 | 30 | :1 | log |  | no | 0.0 |  |
| 753 | `global_mb_knee` | Multiband Knee | float | 0..24 | 5.9 | dB | lin |  | no | 0.0 |  |
| 754 | `global_mb_attack` | Multiband Attack | float | 0.0001..0.1 | 0.0001 | s | log |  | no | 0.0 |  |
| 755 | `global_mb_release` | Multiband Release | float | 0.005..1 | 0.6 | s | log |  | no | 0.0 |  |
| 756 | `global_mb_mix` | Multiband Dry/Wet | float | 0..100 | 70 | % | lin |  | no | 0.0 |  |
| 757 | `global_mb_bass` | Multiband Bass Optimize | float | 0..100 | 0 | % | lin |  | no | 0.0 |  |
| 758 | `global_mb_band01_gain` | Multiband Band 1 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 759 | `global_mb_band02_gain` | Multiband Band 2 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 760 | `global_mb_band03_gain` | Multiband Band 3 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 761 | `global_mb_band04_gain` | Multiband Band 4 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 762 | `global_mb_band05_gain` | Multiband Band 5 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 763 | `global_mb_band06_gain` | Multiband Band 6 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 764 | `global_mb_band07_gain` | Multiband Band 7 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 765 | `global_mb_band08_gain` | Multiband Band 8 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 766 | `global_mb_band09_gain` | Multiband Band 9 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 767 | `global_mb_band10_gain` | Multiband Band 10 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 768 | `global_mb_band11_gain` | Multiband Band 11 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 769 | `global_mb_band12_gain` | Multiband Band 12 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 770 | `global_mb_band13_gain` | Multiband Band 13 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 771 | `global_mb_band14_gain` | Multiband Band 14 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 772 | `global_mb_band15_gain` | Multiband Band 15 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 773 | `global_mb_band16_gain` | Multiband Band 16 Gain | float | -12..12 | 0 | dB | lin |  | no | 0.0 |  |
| 774 | `global_mb_warmth` | Multiband Analog Warmth | float | 0..100 | 16.5 | % | lin |  | no | 0.0 |  |
