# Moogy-V8

A three-layer, analog-style polyphonic synthesizer plug-in (VST3 and Standalone), written in C++17 with [JUCE](https://juce.com). Version 1.3.

![Moogy-V8 Sound page with modulation cables](images/gui/sound.png)

> **Development build, not released.** The plug-in name, company name and plug-in codes are provisional. If they change, projects saved with this build will no longer find the plug-in.

## Features

### Sound engine

- **3 layers**, each a complete synth with its own level, pan, mute, solo and key range for splits and stacks
- **3 oscillators per layer**: triangle, saw and pulse from 32' to 2', shape and pulse width, hard sync on oscillators 2 and 3
- **Drawn waves and wavetables**: draw a wave with the mouse or import a WAV, then sweep the wavetable position
- **FM**: between oscillators, and from any oscillator to either filter
- **Mixer** with noise and drive
- **2 filters per layer**, in series or parallel: a state variable filter (low-pass, high-pass, band-pass, notch) and a 24 dB/oct ladder low-pass
- **Tube saturation** after the filters: 20 voicings with level, warmth and colour. These are the synth's own curves, not models of real valves
- **8, 16 or 32 voices** shared by all layers, with Poly, Mono and Legato modes, up to 8-voice unison, detune and glide
- **2x or 4x oversampling**

### Modulation and motion

- **3 envelopes** per layer (delay, attack, hold, decay, sustain, release)
- **4 LFOs** per layer with 6 shapes, tempo sync, variation, delay and fades
- **Up to 64 modulation routes per layer**, made by dragging a source onto a knob and shown as cables
- **Arpeggiator** per layer: 6 modes, 1 to 4 octaves and a 16-step lane with rests and ratchets
- **16-step sequencer** with pitch, gate and snapshot rows
- **4 snapshots** of the sound that the sequencer can move between
- **Clock** from the host, MIDI clock or an internal tempo

### Effects and output

- **Per layer**: saturation, low-pass, ring modulator, phaser, delay, Delay 2, and chorus or flanger
- **Delay 2**: tempo sync, ping-pong, LFO on the time, and ducking while you play
- **Reverb** for all layers: Room, Hall, Plate, Shimmer and Space, or an impulse response engine that reads your own folder of WAV files (no impulses are included)
- **16-band output compressor** with Auto and Manual modes, a gain knob for each band, bass optimize and analog warmth

### Presets and control

- **12 factory sounds** and **6 starters** (Pluck, Pad, Lead, Bass, Brass, Keys)
- **Preset browser** with search, tags and favorites
- **Randomizer** with an amount from 0.1% to 50%
- **X/Y pad**, pitch and mod wheels, and **MIDI CC learn** for up to 64 mappings
- **Undo and redo**, and a resizable window

## GUI example: build a wobble bass

A short tour of the screen that ends with a playable sound.

```text
+-----------------------------------------------------------------------------+
| Presets, Save, Undo      Tempo   Voices   Output level   Settings, CC learn |
+-----------------------------------------------------------------------------+
| Layer 1-3 | Env 1-3, LFO 1-4, Vel, Key, Wheel, Pad X/Y ... | Page buttons   |
|   pick      drag any of these onto a knob to modulate it     pick a page    |
+-----------------------------------------------------------------------------+
|                                                                             |
|                         Controls of the chosen page                         |
|                                                                             |
+-----------------------------------------------------------------------------+
| Hints for the control you are using                                         |
+-----------------------------------------------------------------------------+
```

1. **Start clean.** Press **Init** in the top bar and stay on **Layer 1**, page **Sound**.
2. **Set the oscillators.** Osc 1: **Saw**, **16'**. Osc 2: **Pulse**, **16'**, with **Freq** at about 0.10 st. In the Mixer, turn **Osc 2** up to 70%.
3. **Close the ladder filter.** In Filters, set the ladder **Cutoff** (the right-hand one) to about 300 Hz and its **Resonance** to 35%. You can click a value and type it.
4. **Make it wobble.** Drag the **LFO 1** button from the top bar onto the ladder **Cutoff** knob. A cable appears. Drag the small square on the cable to change the depth.
5. **Lock it to the beat.** In LFO 1, press **Sync off** so that it reads **Sync on**, then set **Length** to 1/8.
6. **Play one note at a time.** In Voice, choose **Mono** and add a little **Glide**.
7. **Add grit.** Open the **Filters** page, choose a voicing under **Tube Saturation** and raise **Warmth**.
8. **Keep it.** Open **Library**, type a name and press **Save as**.

![Filters page with tube saturation](images/gui/filters.png)

### Mouse and keyboard

| Action | Result |
|---|---|
| Drag a knob up or down | Change the value (hold Shift for fine steps) |
| Mouse wheel | Small steps |
| Double-click a knob | Back to the default |
| Click a value | Type it; Enter applies, Escape cancels |
| Drag a source button onto a knob | New modulation route |
| Drag a cable's square, or its round end | Change the depth; move or remove the route |
| **CC learn**, click a knob, move a hardware control | Map the MIDI controller to it |

## Pages

The pictures below are renders of the 1.3 editor.

<details>
<summary><b>Wave/FM</b>: draw or import waves, wavetable position, oscillator and filter FM</summary>

![Wave/FM page](images/gui/wave-fm.png)
</details>

<details>
<summary><b>Modulation</b>: every route in one list, with a second controller and depth</summary>

![Modulation page](images/gui/modulation.png)
</details>

<details>
<summary><b>Motion</b>: LFO motion, clock, snapshots, arpeggiator and sequencer</summary>

![Motion page](images/gui/motion.png)
</details>

<details>
<summary><b>Effects</b>: seven effects per layer, plus the reverb</summary>

![Effects page](images/gui/effects.png)
</details>

<details>
<summary><b>Layers</b>: on, mute, solo, level, pan and key range</summary>

![Layers page](images/gui/layers.png)
</details>

<details>
<summary><b>Play</b>: X/Y pad, wheels and MIDI CC mappings</summary>

![Play page](images/gui/play.png)
</details>

<details>
<summary><b>Output</b>: 16-band compressor, the last stage</summary>

![Output page](images/gui/output.png)
</details>

## Build

You need CMake 3.22 or newer, Git and a C++17 compiler (on Windows: Visual Studio with the C++ desktop workload). CMake downloads JUCE 9.0.6; to use your own copy, add `-DPOLYSYNTH_JUCE_PATH=/path/to/JUCE`.

Run these in the source folder, the one that holds `CMakeLists.txt`:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

The results are in `build/plugin/SynthPlugin_artefacts/Release/`. On Windows, copy the whole `Moogy-V8.vst3` folder to `C:\Program Files\Common Files\VST3\` and rescan plug-ins in your DAW.

## Status

| | |
|---|---|
| Windows | VST3 and Standalone build; the VST3 passes pluginval |
| Linux | Earlier versions were built and tested; 1.3 has not been confirmed there |
| macOS | Never built (the build files include an AU target) |

Known limits in 1.3:

- **There is no limiter on the output.** Peaks can go above 0 dBFS, so leave some headroom.
- The output compressor's lookahead adds 5 ms of latency, which is reported to the host.
- Changing presets while notes sound can click.
- FM at 100% with a saw wave can alias on high notes.
- Some automated tests still fail, among them preset switching, route edits and FM aliasing.
- `.m1p` preset import is experimental, and some presets import silent.

## License and names

No license has been chosen yet, so no rights are granted for now. JUCE is available under the AGPLv3 or a commercial JUCE license.

Moogy-V8 is an independent project. It is not affiliated with or endorsed by Moog Music or any other company. VST is a trademark of Steinberg Media Technologies GmbH.

## PRESET MAKER 
https://github.com/SannyGrooves/Moogy-V8-Presetmaker
## SDK KIT
https://github.com/SannyGrooves/Moogy-v8-SDK
