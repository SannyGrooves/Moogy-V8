#include "ui/Layout.h"

#include "ui/RouteText.h"

#include "synth/Factory.h"

#include <array>
#include <cstdio>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <utility>

namespace ui
{
namespace
{
    using synth::params::Field;

    struct Builder
    {
        Screen s;
        int panel = -1;
        Page page = Page::common;

        void beginPanel (std::string title, Rect r, bool perLayer = false)
        {
            s.panels.push_back ({ std::move (title), r, page, perLayer });
            panel = static_cast<int> (s.panels.size()) - 1;
        }

        Item& add (Widget w, std::string key, std::string label, Rect r, std::string note = {})
        {
            Item i;
            i.widget = w;
            i.key = std::move (key);
            i.label = std::move (label);
            i.rect = r;
            i.panel = panel;
            i.page = page;
            i.note = std::move (note);
            s.items.push_back (std::move (i));
            return s.items.back();
        }

        Item& control (Widget w, const std::string& id, std::string label, Rect r, std::vector<std::string> segments = {})
        {
            Item& i = add (w, id, std::move (label), r);
            i.parameter = synth::params::indexOf (id);
            i.segments = std::move (segments);
            // The Layers page shows all three layers at once; elsewhere a layer 1 control
            // stands for the layer being edited.
            i.followsLayer = page != Page::layers && id.rfind ("l1_", 0) == 0;
            return i;
        }
        void knob (const std::string& id, std::string label, Rect r) { control (Widget::knob, id, std::move (label), r); }
        void choice (const std::string& id, std::string label, Rect r) { control (Widget::choice, id, std::move (label), r); }
        void number (const std::string& id, std::string label, Rect r) { control (Widget::number, id, std::move (label), r); }
        void toggle (const std::string& id, std::string label, Rect r) { control (Widget::toggle, id, std::move (label), r); }
        void bar (const std::string& id, std::string label, Rect r) { control (Widget::bar, id, std::move (label), r); }

        void unavailable (const std::string& key, std::string label, Rect r, std::string note)
        {
            add (Widget::button, key, std::move (label), r, std::move (note)).available = false;
        }
    };

    Screen build()
    {
        Builder b;
        const auto n = [] (int i) { return std::to_string (i + 1); };

        // ---------------- Header
        b.add (Widget::heading, "title", "Moogy-V8", { 12, 6, 168, 56 });
        const auto button = [&b] (const char* key, const char* label, Rect r, const char* note)
        {
            b.add (Widget::button, key, label, r, note);
        };
        button ("preset.prev", "<", { 188, 18, 26, 32 }, "Load the previous preset in the folder");
        button ("preset.name", "Init", { 216, 18, 112, 32 }, "The current preset. * means it has changed. Opens the Library page");
        button ("preset.next", ">", { 330, 18, 26, 32 }, "Load the next preset in the folder");
        button ("preset.save", "Save", { 362, 18, 48, 32 }, "Save under the current name");
        button ("undo", "Undo", { 414, 18, 48, 32 }, "Undo the last change made on this screen");
        button ("redo", "Redo", { 466, 18, 48, 32 }, "Redo the last undone change");
        button ("init", "Init", { 518, 18, 52, 32 }, "Start from the initial sound. Undo brings the old one back");
        b.add (Widget::readout, "tempo", "Tempo", { 584, 10, 116, 48 },
               "Tempo used by synced LFOs, delay, arpeggiator and sequencer, and where it comes from");
        b.add (Widget::readout, "voices", "Voices", { 706, 10, 74, 48 }, "Voices playing now, out of the voice pool");
        b.add (Widget::poolSelector, "pool", "Voice pool", { 786, 22, 100, 24 }, "Voice pool: a session setting. Changing it fades out all notes");
        b.knob ("global_output_level", "Output", { 900, 1, 78, 66 });
        b.add (Widget::readout, "engine", "Engine", { 1156, 6, 136, 58 },
               "Oversampling in use and the latency reported to the host (it includes the multiband's 5 ms lookahead)");
        b.add (Widget::button, "settings", "Settings", { 1300, 6, 90, 28 }, "Offline quality and screen size");
        button ("midi.learn", "CC learn", { 1300, 38, 90, 26 },
                "Press, click a control, then move a hardware controller. Escape cancels");

        // ---------------- Layers, route sources and pages
        for (int l = 0; l < synth::numLayers; ++l)
            b.add (Widget::button, "layer" + n (l), "Layer " + n (l), { 10 + l * 68, 72, 66, 22 },
                   "Edit layer " + n (l) + " on the Sound, Wave/FM, Modulation, Motion and Effects pages. "
                   "Layers are switched on and mixed on the Layers page");
        const char* const chips[] = { "Env 1", "Env 2", "Env 3", "LFO 1", "LFO 2", "LFO 3", "LFO 4",
                                      "Vel", "Key", "Wheel", "Bend", "ChPr", "PolyPr", "Pad X", "Pad Y" };
        for (int c = 0; c < synth::numModSources - 1; ++c)
            b.add (Widget::chip, std::string ("chip.") + synth::modSourceNames[c + 1], chips[c], { 214 + c * 38, 72, 37, 22 },
                   "Drag onto a control to add a route from this source");
        b.add (Widget::button, "cables", "Cables", { 786, 72, 52, 22 },
               "Show or hide the lines from sources to the controls they move");
        const struct { const char* key; const char* label; int x, w; const char* note; } pages[] = {
            { "page.sound", "Sound", 842, 46, "Oscillators, filters, envelopes, LFOs and voices" },
            { "page.filters", "Filters", 891, 50, "Every filter control in one place, with the mixer, two envelopes and reverb" },
            { "page.wave", "Wave/FM", 944, 60, "Drawn waves, wavetables and FM" },
            { "page.modulation", "Modulation", 1007, 74, "The route editor" },
            { "page.motion", "Motion", 1084, 50, "LFO motion, arpeggiator, sequencer, clock and snapshots" },
            { "page.effects", "Effects", 1137, 52, "Saturation, layer effects and reverb" },
            { "page.layers", "Layers", 1192, 48, "Switch on, mix and split the three layers" },
            { "page.play", "Play", 1243, 36, "X/Y pad, wheels and MIDI CC mappings" },
            { "page.library", "Library", 1282, 54, "Browser, presets and .m1p import" },
            { "page.output", "Output", 1339, 52, "The output multiband compressor, the last stage, with meters" } };
        for (const auto& entry : pages)
            b.add (Widget::button, entry.key, entry.label, { entry.x, 72, entry.w, 22 }, entry.note);

        // ---------------- Oscillators and mixer, row by row
        b.page = Page::sound;
        b.beginPanel ("OSCILLATORS", { 8, 100, 612, 296 }, true);
        for (int o = 0; o < synth::numOscillators; ++o)
        {
            const int y = 122 + o * 90;
            const std::string id = "l1_osc" + n (o) + "_";
            b.add (Widget::heading, "osc" + n (o) + ".label", "Osc " + n (o), { 16, y + 32, 42, 20 });
            b.add (Widget::preview, "preview.osc" + n (o), "Wave shape", { 62, y + 10, 92, 68 }, "Ideal wave shape of the settings");
            b.control (Widget::segmented, id + "wave", "Wave", { 160, y + 12, 168, 28 }, { "Tri", "Saw", "Pulse" });
            b.control (Widget::segmented, id + "octave", "Octave", { 160, y + 48, 168, 28 }, { "32'", "16'", "8'", "4'", "2'" });
            b.knob (id + "freq", "Freq", { 338, y + 6, 66, 78 });
            b.knob (id + "shape", "Shape", { 406, y + 6, 66, 78 });
            b.knob (id + "width", "Width", { 474, y + 6, 66, 78 });
            if (o > 0)
                b.control (Widget::toggle, id + "sync", "Sync", { 546, y + 30, 66, 30 });
        }

        b.beginPanel ("MIXER", { 626, 100, 150, 296 }, true);
        for (int o = 0; o < synth::numOscillators; ++o)
            b.knob ("l1_osc" + n (o) + "_level", "Osc " + n (o), { 630, 128 + o * 90, 70, 78 });
        b.knob ("l1_noise_level", "Noise", { 702, 128, 70, 78 });
        b.knob ("l1_mix_drive", "Drive", { 702, 218, 70, 78 });

        // ---------------- Filters
        b.beginPanel ("FILTERS", { 782, 100, 610, 296 }, true);
        b.control (Widget::toggle, "l1_svf_on", "SVF", { 790, 124, 70, 26 });
        b.control (Widget::segmented, "l1_svf_mode", "SVF mode", { 866, 124, 216, 26 }, { "LP", "HP", "BP", "Notch" });
        b.control (Widget::toggle, "l1_ladder_on", "Ladder", { 1094, 124, 82, 26 });
        b.add (Widget::heading, "ladder.caption", "24 dB/oct low-pass", { 1184, 124, 200, 26 });
        for (int f = 0; f < 2; ++f)
        {
            const int x = f == 0 ? 790 : 1094;
            const std::string id = f == 0 ? "l1_svf_" : "l1_ladder_";
            b.add (Widget::preview, "preview.filter" + n (f), "Response", { x, 156, 292, 90 },
                   "Small-signal response at the base cutoff. Envelope, key tracking, modulation and drive are not shown");
            b.knob (id + "cutoff", "Cutoff", { x, 254, 72, 80 });
            b.knob (id + "res", "Resonance", { x + 73, 254, 72, 80 });
            b.knob (id + "keytrack", "Key track", { x + 146, 254, 72, 80 });
            b.knob (id + "env2", "Env 2 amt", { x + 219, 254, 72, 80 });
        }
        b.add (Widget::heading, "routing.caption", "Routing", { 890, 350, 80, 28 });
        b.control (Widget::segmented, "l1_filter_routing", "Routing", { 978, 350, 220, 28 }, { "Series", "Parallel" });

        // ---------------- Envelopes
        const char* const envelopeTitles[] = { "ENVELOPE 1: AMP LEVEL", "ENVELOPE 2: FILTERS", "ENVELOPE 3: FREE (ROUTES)" };
        const int envelopeX[] = { 8, 470, 932 }, envelopeW[] = { 458, 458, 460 };
        for (int e = 0; e < synth::numEnvelopes; ++e)
        {
            const int x = envelopeX[e];
            b.beginPanel (envelopeTitles[e], { x, 402, envelopeW[e], 178 }, true);
            b.add (Widget::preview, "preview.env" + n (e), "Envelope shape", { x + 8, 424, envelopeW[e] - 16, 64 },
                   "Shape of the settings. The time axis is compressed");
            const char* const part[] = { "delay", "attack", "hold", "decay", "sustain", "release" };
            const char* const text[] = { "Delay", "Attack", "Hold", "Decay", "Sustain", "Release" };
            for (int k = 0; k < 6; ++k)
                b.knob ("l1_env" + n (e) + "_" + part[k], text[k], { x + 7 + k * 74, 494, 74, 80 });
        }

        // ---------------- LFOs
        for (int l = 0; l < synth::numLfos; ++l)
        {
            const int x = 8 + l * 256;
            const std::string id = "l1_lfo" + n (l) + "_";
            b.beginPanel ("LFO " + n (l), { x, 586, 252, 186 }, true);
            b.add (Widget::preview, "preview.lfo" + n (l), "LFO shape", { x + 8, 608, 236, 40 }, "Shape of the settings, not live movement");
            b.control (Widget::segmented, id + "wave", "Wave", { x + 6, 654, 240, 24 }, { "Sin", "Tri", "Saw", "Ramp", "Sqr", "S&H" });
            b.knob (id + "rate", "Rate", { x + 10, 684, 76, 80 });
            b.control (Widget::toggle, id + "sync", "Sync", { x + 94, 710, 62, 28 });
            b.knob (id + "division", "Length", { x + 164, 684, 80, 80 });
        }

        // ---------------- Voice
        b.beginPanel ("VOICE", { 1032, 586, 360, 186 }, true);
        b.control (Widget::segmented, "l1_voice_mode", "Voice mode", { 1042, 612, 340, 28 }, { "Poly", "Mono", "Legato" });
        b.knob ("l1_unison", "Unison", { 1037, 654, 70, 80 });
        b.knob ("l1_detune", "Detune", { 1107, 654, 70, 80 });
        b.knob ("l1_glide", "Glide", { 1177, 654, 70, 80 });
        b.knob ("global_bend_range", "Bend", { 1247, 654, 70, 80 });
        b.knob ("l1_velocity_sens", "Velocity", { 1317, 654, 70, 80 });
        b.add (Widget::tile, "tile.amplevel", "Amp", { 1040, 744, 118, 22 },
               "Amp level as routes move it. Drop a source here to add a route to it");
        b.add (Widget::tile, "tile.pan", "Pan", { 1162, 744, 94, 22 },
               "Pan as routes move it. Drop a source here to add a route to it");
        b.add (Widget::readout, "routes", "Routes", { 1264, 744, 122, 22 },
               "Routes are edited on the Modulation page");

        // Stops short of the corner, where the window's resize handle is.
        b.panel = -1;
        b.add (Widget::heading, "previews.caption", "Graphs show settings, not live audio", { 1040, 777, 332, 20 });

        // ---------------- Filters page: every filter control in one place
        // (docs/FILTERS_PAGE_PLAN.md). Each control here is a second copy of one with its
        // own place on another page; both drive the same parameter.
        b.page = Page::filters;
        const auto quick = [&b] (Widget w, const std::string& id, std::string label, Rect r,
                                 std::vector<std::string> segments = {})
        {
            Item& item = b.control (w, id, std::move (label), r, std::move (segments));
            item.key = "quick." + id;
            item.secondCopy = true;
        };
        const auto quickKnob = [&quick] (const std::string& id, std::string label, Rect r)
        {
            quick (Widget::knob, id, std::move (label), r);
        };

        b.beginPanel ("MIXER", { 8, 100, 130, 672 }, true);
        {
            const std::pair<const char*, const char*> sources[] = {
                { "l1_osc1_level", "Osc 1" }, { "l1_osc2_level", "Osc 2" }, { "l1_osc3_level", "Osc 3" },
                { "l1_noise_level", "Noise" }, { "l1_mix_drive", "Drive" } };
            for (int i = 0; i < static_cast<int> (std::size (sources)); ++i)
                quickKnob (sources[i].first, sources[i].second, { 25, 128 + i * 128, 96, 112 });
        }

        b.beginPanel ("MAIN FILTERS", { 144, 100, 452, 396 }, true);
        for (int f = 0; f < 2; ++f)
        {
            const int x = f == 0 ? 152 : 376;
            const std::string id = f == 0 ? "l1_svf_" : "l1_ladder_";
            quick (Widget::toggle, id + "on", f == 0 ? "SVF" : "Ladder", { x, 124, 212, 28 });
            b.add (Widget::preview, "preview.filter.quick" + n (f), "Response", { x, 156, 212, 62 },
                   "Small-signal response at the base cutoff. Envelope, key tracking, modulation and drive are not shown");
            quickKnob (id + "cutoff", "Cutoff", { x + 30, 222, 152, 112 });
            quickKnob (id + "res", "Resonance", { x + 56, 336, 100, 92 });
        }
        quick (Widget::segmented, "l1_svf_mode", "SVF mode", { 152, 432, 212, 26 }, { "LP", "HP", "BP", "Notch" });
        b.add (Widget::heading, "quick.ladder.caption", "24 dB/oct low-pass", { 412, 432, 176, 26 });
        b.add (Widget::heading, "quick.routing.caption", "Routing", { 160, 464, 80, 26 });
        quick (Widget::segmented, "l1_filter_routing", "Routing", { 256, 464, 220, 26 }, { "Series", "Parallel" });

        b.beginPanel ("CUTOFF MODULATION", { 144, 502, 452, 270 }, true);
        b.add (Widget::heading, "quick.mod.svf", "State variable", { 160, 526, 196, 20 });
        b.add (Widget::heading, "quick.mod.ladder", "Ladder", { 384, 526, 196, 20 });
        for (int f = 0; f < 2; ++f)
        {
            const int x = f == 0 ? 152 : 376;
            const std::string id = f == 0 ? "l1_svf_" : "l1_ladder_";
            quickKnob (id + "env2", "Env 2 amt", { x, 552, 70, 96 });
            quickKnob (id + "keytrack", "Key track", { x + 71, 552, 70, 96 });
            quickKnob (id + "fm", "FM amt", { x + 142, 552, 70, 96 });
        }
        b.add (Widget::heading, "quick.fm.caption", "FM from", { 160, 668, 70, 28 });
        quick (Widget::segmented, "l1_filter_fm_from", "Filter FM source", { 232, 668, 356, 28 },
               { "Off", "Osc 1", "Osc 2", "Osc 3" });
        b.add (Widget::heading, "quick.mod.note1", "For LFO or other movement, drag a source from", { 160, 718, 428, 20 });
        b.add (Widget::heading, "quick.mod.note2", "the top bar onto a Cutoff knob.", { 160, 740, 428, 20 });

        for (int k = 0; k < 2; ++k)
        {
            const int e = k == 0 ? 1 : 0;                        // the filter envelope on top
            const int y = 100 + k * 192;
            b.beginPanel (k == 0 ? "FILTER ENVELOPE (ENV 2)" : "AMPLIFIER ENVELOPE (ENV 1)", { 602, y, 470, 186 }, true);
            b.add (Widget::preview, "preview.env.quick" + n (e), "Envelope shape", { 610, y + 24, 454, 66 },
                   "Shape of the settings. The time axis is compressed");
            const char* const part[] = { "delay", "attack", "hold", "decay", "sustain", "release" };
            const char* const text[] = { "Delay", "Attack", "Hold", "Decay", "Sustain", "Release" };
            for (int p = 0; p < 6; ++p)
                quickKnob ("l1_env" + n (e) + "_" + part[p], text[p], { 609 + p * 76, y + 93, 76, 90 });
        }

        // The tube stage (docs/TUBE_AND_FINAL_PLAN.md). These four have no other place.
        b.beginPanel ("TUBE SATURATION: AFTER BOTH FILTERS", { 602, 484, 470, 288 }, true);
        b.add (Widget::heading, "tube.caption", "Tube", { 610, 507, 56, 28 });
        b.control (Widget::choice, "l1_tube_type", "", { 670, 507, 394, 28 });
        b.add (Widget::readout, "tube.description", "Voicing", { 610, 537, 454, 18 }, "What this voicing does");
        b.bar ("l1_tube_saturation", "Saturation level", { 610, 556, 454, 38 });
        b.bar ("l1_tube_warmth", "Warmth", { 610, 598, 454, 38 });
        b.bar ("l1_tube_colour", "Saturation colour", { 610, 640, 454, 38 });
        b.add (Widget::preview, "preview.tube", "Tube shape", { 610, 683, 454, 66 },
               "One cycle of a 220 Hz test tone: grey in, colour out. Worked out by the tube stage; not what you are playing");
        b.add (Widget::heading, "tube.note", "Own voicings: no real valve was modelled. Acts on the whole layer.",
               { 610, 751, 454, 18 });

        b.beginPanel ("LAYER LOW-PASS AND DELAY FILTERS", { 1078, 100, 314, 440 }, true);
        b.add (Widget::heading, "quick.fxlp.caption", "Layer low-pass", { 1088, 124, 290, 20 });
        quick (Widget::toggle, "l1_fxlp_on", "Low-pass", { 1086, 148, 130, 28 });
        quickKnob ("l1_fxlp_cutoff", "Cutoff", { 1114, 184, 110, 100 });
        quickKnob ("l1_fxlp_res", "Resonance", { 1246, 184, 110, 100 });
        // The delays' feedback cuts act only while their delay is on, so each delay's on
        // switch sits here too (both are off by default; crashreport F2).
        quick (Widget::toggle, "l1_delay_on", "Delay", { 1086, 296, 146, 26 });
        quick (Widget::toggle, "l1_delay2_on", "Delay 2", { 1238, 296, 146, 26 });
        quickKnob ("l1_delay_lowcut", "Delay low cut", { 1086, 328, 146, 98 });
        quickKnob ("l1_delay_highcut", "Delay high cut", { 1238, 328, 146, 98 });
        quickKnob ("l1_delay2_lowcut", "Delay 2 low cut", { 1086, 432, 146, 98 });
        quickKnob ("l1_delay2_highcut", "Delay 2 high cut", { 1238, 432, 146, 98 });

        b.beginPanel ("MASTER FX: REVERB, ALL LAYERS", { 1078, 546, 314, 226 });
        quick (Widget::toggle, "global_reverb_on", "Reverb", { 1086, 572, 140, 30 });
        quick (Widget::segmented, "global_reverb_type", "Reverb type", { 1086, 610, 298, 28 },
               { "Room", "Hall", "Plate", "Shimmer", "Space" });
        quickKnob ("global_reverb_decay", "Decay", { 1114, 646, 110, 118 });
        quickKnob ("global_reverb_mix", "Mix", { 1246, 646, 110, 118 });

        // ---------------- Wave and FM page (F11, F12)
        b.page = Page::wave;
        for (int o = 0; o < synth::numOscillators; ++o)
        {
            const int y = 100 + o * 225;
            const std::string id = "l1_osc" + n (o) + "_";
            b.beginPanel ("OSCILLATOR " + n (o) + ": WAVE AND FM", { 8, y, 1100, 221 }, true);
            b.add (Widget::waveEditor, "wave.editor" + n (o), "Oscillator " + n (o) + " wave", { 16, y + 24, 560, 189 },
                   "Drag to draw one cycle. Used when the type is Drawn or Wavetable");
            b.control (Widget::segmented, id + "type", "Wave type", { 590, y + 28, 240, 28 }, { "Analog", "Drawn", "Wavetable" });
            b.add (Widget::button, "wave.import" + n (o), "Import WAV...", { 590, y + 66, 116, 28 },
                   "Load 1 to 256 frames of 2048 samples from a .wav file");
            b.add (Widget::button, "wave.reset" + n (o), "Reset to sine", { 714, y + 66, 116, 28 },
                   "Remove the drawn or imported wave. Undo brings it back");
            b.add (Widget::readout, "wave.info" + n (o), "Wave", { 590, y + 102, 240, 40 }, "What this oscillator holds");
            b.knob (id + "position", "Position", { 848, y + 28, 90, 82 });
            b.add (Widget::heading, "fm.caption" + n (o), "FM from", { 590, y + 160, 62, 28 });
            std::vector<std::string> from { "Off" };
            for (int other = 0; other < synth::numOscillators; ++other)
                if (other != o)
                    from.push_back ("Osc " + n (other));
            b.control (Widget::segmented, id + "fm_from", "FM source", { 656, y + 160, 174, 28 }, from);
            b.knob (id + "fm", "FM amount", { 848, y + 128, 90, 82 });
        }
        b.beginPanel ("FILTER FM", { 1114, 100, 278, 671 }, true);
        b.control (Widget::segmented, "l1_filter_fm_from", "Filter FM source", { 1122, 130, 262, 28 },
                   { "Off", "Osc 1", "Osc 2", "Osc 3" });
        b.knob ("l1_svf_fm", "SVF FM", { 1136, 172, 110, 110 });
        b.knob ("l1_ladder_fm", "Ladder FM", { 1260, 172, 110, 110 });
        const char* const fmNotes[] = { "At 100% the cutoff swings up to", "5 octaves each way. When the",
                                        "source is above 1 kHz the swing", "shrinks in proportion, to limit",
                                        "aliasing.", "", "Oscillator FM of a saw wave at",
                                        "100% can alias on high notes.", "", "No FM setting has been judged", "by ear." };
        for (int i = 0; i < static_cast<int> (std::size (fmNotes)); ++i)
            if (fmNotes[i][0] != 0)
                b.add (Widget::heading, "fm.note" + std::to_string (i), fmNotes[i], { 1130, 300 + i * 20, 250, 18 });

        // ---------------- Motion page (F13, F17 to F19)
        b.page = Page::motion;
        b.beginPanel ("LFO MOTION", { 8, 100, 520, 260 }, true);
        for (int l = 0; l < synth::numLfos; ++l)
        {
            const int y = 124 + l * 58;
            const std::string id = "l1_lfo" + n (l) + "_";
            b.add (Widget::heading, "motion.lfo" + n (l), "LFO " + n (l), { 16, y + 18, 50, 20 });
            b.knob (id + "variation", "Variation", { 76, y, 100, 56 });
            b.knob (id + "delay", "Delay", { 188, y, 100, 56 });
            b.knob (id + "fade_in", "Fade in", { 300, y, 100, 56 });
            b.knob (id + "fade_out", "Fade out", { 412, y, 100, 56 });
        }
        b.beginPanel ("CLOCK", { 534, 100, 330, 260 });
        b.control (Widget::segmented, "global_clock_source", "Clock source", { 542, 128, 314, 28 },
                   { "Host", "Auto", "MIDI", "Internal" });
        b.knob ("global_tempo", "Internal tempo", { 649, 166, 100, 88 });
        b.add (Widget::readout, "clock.status", "Clock in use", { 542, 266, 314, 72 },
               "MIDI clock only arrives if the host passes it to this plug-in. Not tried in any host");
        b.beginPanel ("SNAPSHOTS", { 870, 100, 522, 260 });
        for (int i = 0; i < synth::numSnapshots; ++i)
        {
            const int y = 126 + i * 44;
            b.add (Widget::readout, "snapshot.state" + n (i), "Snapshot " + n (i), { 878, y, 290, 34 },
                   "A snapshot holds sound controls of all three layers");
            b.add (Widget::button, "snapshot.capture" + n (i), "Capture", { 1180, y + 3, 100, 28 },
                   "Store the controls as they are now in snapshot " + n (i));
            b.add (Widget::button, "snapshot.clear" + n (i), "Clear", { 1290, y + 3, 90, 28 },
                   "Empty snapshot " + n (i));
        }
        b.add (Widget::heading, "snapshot.note", "The sequencer's Snap row moves the sound between these.", { 878, 312, 506, 22 });

        b.beginPanel ("ARPEGGIATOR", { 8, 366, 1384, 168 }, true);
        b.toggle ("l1_arp_on", "Arp", { 16, 404, 80, 30 });
        b.choice ("l1_arp_mode", "Mode", { 104, 390, 140, 46 });
        b.choice ("l1_arp_rate", "Rate", { 252, 390, 110, 46 });
        b.number ("l1_arp_octaves", "Octaves", { 370, 390, 90, 46 });
        b.knob ("l1_arp_gate", "Gate", { 468, 387, 74, 70 });
        b.toggle ("l1_arp_hold", "Hold", { 550, 404, 90, 30 });
        b.number ("l1_arp_length", "Lane steps", { 648, 390, 90, 46 });
        b.add (Widget::heading, "arp.caption", "Lane: what each step does. The lit step is the one playing.",
               { 760, 404, 620, 30 });
        for (int i = 0; i < synth::numArpSteps; ++i)
        {
            const std::string number = (i < 9 ? "0" : "") + std::to_string (i + 1);
            b.choice ("l1_arp_step" + number, std::to_string (i + 1), { 16 + i * 86, 466, 82, 58 });
        }

        b.beginPanel ("SEQUENCER: ALL LAYERS", { 8, 540, 1384, 232 });
        b.toggle ("global_seq_on", "Sequencer", { 16, 578, 110, 30 });
        b.control (Widget::segmented, "global_seq_mode", "Sequencer mode", { 134, 578, 190, 30 }, { "Notes", "Gate + arp" });
        b.number ("global_seq_steps", "Steps", { 332, 566, 80, 46 });
        b.choice ("global_seq_rate", "Rate", { 420, 566, 110, 46 });
        b.knob ("global_seq_gate", "Gate", { 538, 562, 74, 70 });
        b.knob ("global_seq_slew", "Snap slew", { 620, 562, 74, 70 });
        b.toggle ("global_seq_key_transpose", "Key transpose", { 704, 578, 150, 30 });
        b.add (Widget::readout, "seq.status", "Sequencer", { 866, 566, 518, 46 }, "Runs while a key is held");
        b.add (Widget::heading, "seq.row.pitch", "Pitch", { 16, 650, 46, 18 });
        b.add (Widget::heading, "seq.row.gate", "Gate", { 16, 692, 46, 18 });
        b.add (Widget::heading, "seq.row.snapshot", "Snap", { 16, 734, 46, 18 });
        for (int i = 0; i < synth::numSequencerSteps; ++i)
        {
            const std::string number = (i < 9 ? "0" : "") + std::to_string (i + 1);
            const std::string id = "global_seq_step" + number + "_";
            const int x = 70 + i * 82;
            b.number (id + "transpose", std::to_string (i + 1), { x, 636, 78, 46 });
            b.toggle (id + "gate", "Gate", { x, 688, 78, 26 });
            b.choice (id + "snapshot", "", { x, 726, 78, 30 });
        }

        // ---------------- Effects page (F14 to F16), in the order they run (D112)
        b.page = Page::effects;
        const auto effectPanel = [&b] (const char* title, int column, int row)
        {
            const Rect r { 8 + column * 346, 100 + row * 264, 340, 258 };
            b.beginPanel (title, r, true);
            return r;
        };
        const auto knobs = [&b] (const Rect& p, int y, std::initializer_list<std::pair<const char*, const char*>> list)
        {
            int k = 0;
            for (const auto& [id, label] : list)
                b.knob (id, label, { p.x + 8 + 82 * k++, y, 80, 80 });
        };
        {
            const auto p = effectPanel ("1  SATURATION", 0, 0);
            b.control (Widget::segmented, "l1_sat_type", "Saturation type", { p.x + 8, p.y + 28, 324, 28 },
                       { "Off", "Valve", "Transformer" });
            knobs (p, p.y + 110, { { "l1_sat_drive", "Drive" }, { "l1_sat_mix", "Mix" } });
        }
        {
            const auto p = effectPanel ("2  LOW-PASS", 1, 0);
            b.toggle ("l1_fxlp_on", "Low-pass", { p.x + 8, p.y + 28, 130, 28 });
            knobs (p, p.y + 110, { { "l1_fxlp_cutoff", "Cutoff" }, { "l1_fxlp_res", "Resonance" } });
        }
        {
            const auto p = effectPanel ("3  RING MODULATOR", 2, 0);
            b.toggle ("l1_ring_on", "Ring", { p.x + 8, p.y + 28, 130, 28 });
            knobs (p, p.y + 110, { { "l1_ring_freq", "Frequency" }, { "l1_ring_mix", "Mix" } });
        }
        {
            const auto p = effectPanel ("4  PHASER", 3, 0);
            b.toggle ("l1_phaser_on", "Phaser", { p.x + 8, p.y + 28, 130, 28 });
            knobs (p, p.y + 110, { { "l1_phaser_rate", "Rate" }, { "l1_phaser_depth", "Depth" },
                                   { "l1_phaser_feedback", "Feedback" }, { "l1_phaser_mix", "Mix" } });
        }
        {
            const auto p = effectPanel ("5  DELAY", 0, 1);
            b.toggle ("l1_delay_on", "Delay", { p.x + 8, p.y + 28, 130, 28 });
            b.toggle ("l1_delay_sync", "Sync", { p.x + 146, p.y + 28, 130, 28 });
            b.choice ("l1_delay_division", "Length", { p.x + 8, p.y + 66, 150, 46 });
            b.add (Widget::readout, "delay.time", "Time in use", { p.x + 168, p.y + 66, 164, 46 },
                   "A synced length longer than 2 s is halved until it fits");
            const std::pair<const char*, const char*> delayKnobs[] = {
                { "l1_delay_time", "Time" }, { "l1_delay_feedback", "Feedback" }, { "l1_delay_mix", "Mix" },
                { "l1_delay_lowcut", "Low cut" }, { "l1_delay_highcut", "High cut" } };
            int k = 0;
            for (const auto& [id, label] : delayKnobs)
                b.knob (id, label, { p.x + 4 + 66 * k++, p.y + 130, 64, 84 });
            b.add (Widget::heading, "delay.note", "Low and high cut sit in the feedback: each echo is darker or thinner.",
                   { p.x + 8, p.y + 224, 324, 20 });
        }
        {
            // 1.3 (D069): delay 2 took the place of the pattern filter and the tracking oscillator.
            const Rect p { 8 + 346, 100 + 264, 686, 258 };
            b.beginPanel ("6  DELAY 2: MODULATED, SYNCED TO THE BEAT", p, true);
            b.toggle ("l1_delay2_on", "Delay 2", { p.x + 8, p.y + 28, 130, 28 });
            b.toggle ("l1_delay2_sync", "Sync", { p.x + 146, p.y + 28, 130, 28 });
            b.toggle ("l1_delay2_pingpong", "Ping-pong", { p.x + 284, p.y + 28, 130, 28 });
            b.choice ("l1_delay2_division", "Length", { p.x + 8, p.y + 66, 150, 46 });
            b.add (Widget::readout, "delay2.time", "Time in use", { p.x + 168, p.y + 66, 164, 46 },
                   "1 bar to 1/32, dotted and triplet, from the tempo. With sync off, Time sets it in ms. Longer than 4 s is halved");
            b.choice ("l1_delay2_mod_rate", "LFO length", { p.x + 342, p.y + 66, 150, 46 });
            const std::pair<const char*, const char*> delay2Knobs[] = {
                { "l1_delay2_time", "Time" }, { "l1_delay2_feedback", "Feedback" }, { "l1_delay2_mix", "Mix" },
                { "l1_delay2_lowcut", "Low cut" }, { "l1_delay2_highcut", "High cut" },
                { "l1_delay2_mod_depth", "LFO depth" }, { "l1_delay2_duck", "Ducking" } };
            int k = 0;
            for (const auto& [id, label] : delay2Knobs)
                b.knob (id, label, { p.x + 8 + 82 * k++, p.y + 130, 80, 84 });
            b.add (Widget::heading, "delay2.note",
                   "The LFO swings the time up to 10 ms, one cycle per LFO length of the beat. Ducking dips the echoes while the layer plays.",
                   { p.x + 8, p.y + 224, 670, 20 });
        }
        {
            const auto p = effectPanel ("7  CHORUS / FLANGER", 3, 1);
            b.toggle ("l1_chorus_on", "Chorus", { p.x + 8, p.y + 28, 120, 28 });
            b.control (Widget::segmented, "l1_chorus_mode", "Chorus mode", { p.x + 136, p.y + 28, 196, 28 },
                       { "Chorus", "Flanger" });
            knobs (p, p.y + 110, { { "l1_chorus_rate", "Rate" }, { "l1_chorus_depth", "Depth" },
                                   { "l1_chorus_feedback", "Feedback" }, { "l1_chorus_mix", "Mix" } });
        }
        b.beginPanel ("REVERB: ALL LAYERS", { 8, 628, 1384, 144 });
        b.toggle ("global_reverb_on", "Reverb", { 16, 652, 110, 30 });
        b.control (Widget::segmented, "global_reverb_engine", "Reverb engine", { 16, 692, 200, 30 }, { "Algorithmic", "IR" });
        b.control (Widget::segmented, "global_reverb_type", "Reverb type", { 230, 652, 430, 30 },
                   { "Room", "Hall", "Plate", "Shimmer", "Space" });
        b.number ("global_reverb_ir", "IR", { 230, 690, 70, 46 });
        b.add (Widget::button, "reverb.ir.pick", "Pick IR...", { 306, 704, 100, 28 },
               "Choose one of the 120 impulses from the IR folder by name");
        b.add (Widget::readout, "reverb.ir.name", "Impulse", { 414, 690, 246, 46 },
               "The impulse the IR engine plays, and how long it is");
        b.knob ("global_reverb_decay", "Decay", { 670, 652, 90, 100 });
        b.knob ("global_reverb_mix", "Mix", { 764, 652, 90, 100 });
        b.knob ("global_reverb_lowcut", "Low cut", { 858, 652, 90, 100 });
        b.knob ("global_reverb_highcut", "High cut", { 952, 652, 90, 100 });
        b.add (Widget::button, "reverb.ir.folder", "IR folder...", { 1054, 652, 120, 28 },
               "Choose the folder the IR engine reads its impulses from. 120 are picked from it at random, always the same ones for the same folder");
        b.add (Widget::readout, "reverb.ir.folderpath", "IR folder", { 1054, 690, 330, 46 },
               "Where the impulses come from. None ship with the plug-in");
        b.add (Widget::heading, "effects.note",
               "Effects run in the numbered order; reverb is last. Cuts act on the wet sound only. Not judged by ear.",
               { 1184, 652, 200, 30 });

        // ---------------- Layers page (F09)
        b.page = Page::layers;
        for (int l = 0; l < synth::numLayers; ++l)
        {
            const int x = l == 0 ? 8 : (l == 1 ? 470 : 932);
            const std::string id = "l" + n (l) + "_";
            b.beginPanel ("LAYER " + n (l), { x, 100, l == 2 ? 460 : 458, 671 });
            b.toggle (id + "on", "Layer", { x + 20, 136, 130, 34 });
            b.toggle (id + "mute", "Mute", { x + 164, 136, 130, 34 });
            b.toggle (id + "solo", "Solo", { x + 308, 136, 130, 34 });
            b.knob (id + "level", "Level", { x + 60, 200, 140, 130 });
            b.knob (id + "pan", "Pan", { x + 256, 200, 140, 130 });
            b.number (id + "key_low", "Lowest key", { x + 40, 356, 170, 48 });
            b.number (id + "key_high", "Highest key", { x + 248, 356, 170, 48 });
            b.add (Widget::readout, "layer.info" + n (l), "State", { x + 20, 436, 418, 64 }, "What this layer is doing");
            if (l == 0)
            {
                const char* const notes[] = { "All layers share one voice pool. A note takes", "a voice in every layer that is on and covers",
                                              "its key (more with unison). When the pool is full,", "released, then oldest, notes give way, a layer",
                                              "at a time. Mute and solo change only the mix:", "muted layers still use voices." };
                for (int i = 0; i < static_cast<int> (std::size (notes)); ++i)
                    b.add (Widget::heading, "layers.note" + std::to_string (i), notes[i], { x + 20, 540 + i * 22, 420, 20 });
            }
        }
        // ---------------- Play page (F22)
        b.page = Page::play;
        b.beginPanel ("X/Y PAD", { 8, 100, 560, 672 });
        b.add (Widget::xyPad, "xy.pad", "X/Y pad", { 48, 126, 480, 450 },
               "Drag to set both pad values. Double-click centres them. The pad moves only what routes take from Pad X and Pad Y");
        b.knob ("global_xy_x", "Pad X", { 130, 584, 110, 100 });
        b.knob ("global_xy_y", "Pad Y", { 336, 584, 110, 100 });
        b.add (Widget::readout, "xy.routes", "Pad routes", { 16, 694, 544, 40 }, "What the pad moves now");
        b.add (Widget::heading, "xy.note", "To use it: drag the Pad X or Pad Y chip onto a control.", { 16, 740, 544, 22 });
        b.beginPanel ("WHEELS", { 576, 100, 200, 672 });
        b.add (Widget::wheel, "wheel.pitch", "Pitch", { 590, 130, 80, 480 },
               "Bends every layer, like a MIDI pitch wheel. Springs back to the centre");
        b.add (Widget::wheel, "wheel.mod", "Mod", { 686, 130, 80, 480 },
               "Like the MIDI mod wheel, on every layer. Stays where you leave it");
        b.add (Widget::readout, "wheel.values", "Wheels", { 584, 620, 184, 40 }, "The wheel values the engine has now");
        b.add (Widget::heading, "wheel.note1", "Not saved, no undo.", { 584, 670, 184, 20 });
        b.add (Widget::heading, "wheel.note2", "Off while bypassed.", { 584, 694, 184, 20 });
        b.beginPanel ("MIDI CC MAPPINGS: SAVED WITH THE PROJECT", { 784, 100, 608, 672 });
        b.add (Widget::readout, "midi.status", "CC learn", { 792, 126, 592, 44 }, "What CC learn is doing");
        b.add (Widget::mappingList, "midi.list", "Mappings", { 792, 178, 592, 22 * mappingRowHeight },
               "Each controller and the control it moves");
        b.add (Widget::readout, "midi.count", "Mapping count", { 792, 736, 420, 28 });
        button ("midi.clear", "Clear all", { 1234, 736, 150, 28 }, "Remove every controller mapping");

        // ---------------- Modulation page
        b.page = Page::modulation;
        b.beginPanel ("MODULATION ROUTES", { 8, 100, 1384, 672 }, true);
        for (int c = 0; c < static_cast<int> (RouteColumn::remove); ++c)
        {
            const auto column = static_cast<RouteColumn> (c);
            const auto cell = routeCell (column);
            b.add (Widget::heading, "route.title." + std::to_string (c), routeColumnTitle (column),
                   { 16 + cell.x, 124, cell.w, 18 });
        }
        b.add (Widget::routeList, "route.list", "Routes", { 16, 144, 1368, 20 * routeRowHeight },
               "One row for each route. The wheel always scrolls here");
        b.add (Widget::button, "route.add", "Add route", { 16, 749, 130, 20 }, "Uses the lowest free slot");
        b.add (Widget::readout, "route.count", "Route count", { 158, 749, 900, 20 });

        // ---------------- Library page
        b.page = Page::library;
        b.beginPanel ("PRESET LIBRARY", { 8, 100, 1384, 672 });
        button ("library.loadfile", "Load from file...", { 16, 126, 150, 28 }, "Load a .polypreset, .xml or .m1p file from anywhere");
        button ("library.import", "Import .m1p file...", { 174, 126, 160, 28 },
                "Read one synth of a .m1p file. Approximate: not checked by ear or against any hardware");
        button ("library.report", "Import report", { 342, 126, 120, 28 }, "What the last import did");
        button ("library.save", "Save", { 490, 126, 80, 28 }, "Save under the current name");
        b.add (Widget::nameBox, "library.name", "Preset name", { 578, 126, 300, 28 }, "Type a name for Save as");
        button ("library.saveas", "Save as", { 886, 126, 90, 28 }, "Save under the typed name");
        button ("library.folder", "Show folder", { 1134, 126, 120, 28 }, "Open the preset folder in the file manager");
        button ("library.refresh", "Refresh", { 1262, 126, 122, 28 }, "Read the folder again");
        // The browser (F20): search and filters, then the loaded sound's star and tags.
        b.add (Widget::nameBox, "library.search", "Search", { 16, 162, 300, 28 },
               "Every word typed must be in a preset's name or in one of its tags");
        const struct { const char* key; const char* label; int x, w; const char* note; } sources[] = {
            { "library.source.all", "All", 326, 56, "Factory sounds and your presets" },
            { "library.source.factory", "Factory", 386, 76, "The sounds built into the plug-in. Nobody has listened to them yet" },
            { "library.source.mine", "Mine", 466, 60, "The presets in your folder" },
            { "library.source.favorites", "Favorites", 530, 84, "Only the sounds you have starred" } };
        for (const auto& entry : sources)
            button (entry.key, entry.label, { entry.x, 162, entry.w, 28 }, entry.note);
        b.add (Widget::tagFilter, "library.tagfilter", "Tag", { 624, 162, 180, 28 }, "Show only sounds with this tag");
        button ("library.clear", "Clear filters", { 814, 162, 110, 28 }, "Show every sound again");
        button ("library.export", "Export favorites...", { 1214, 162, 170, 28 },
                "Copy every starred sound into a folder you choose, as .polypreset files. Nothing is replaced");
        b.add (Widget::readout, "library.selected", "Loaded sound", { 16, 196, 700, 28 });
        button ("library.favorite", "Add to favorites", { 726, 196, 160, 28 }, "Star the loaded sound");
        b.add (Widget::nameBox, "library.tags", "Tags", { 896, 196, 370, 28 }, "Tags for the loaded preset, separated by commas");
        button ("library.settags", "Set tags", { 1276, 196, 108, 28 }, "Replace the loaded preset's tags");
        // F21: one click replaces the sound with a plain starting point.
        b.add (Widget::heading, "starter.label", "Start from:", { 16, 230, 90, 26 });
        for (int k = 0; k < synth::factory::numKinds; ++k)
        {
            const char* const labels[] = { "Pluck", "Pad", "Lead", "Bass", "Brass", "Keys" };
            b.add (Widget::button, std::string ("starter.") + synth::factory::kindNames[k], labels[k],
                   { 112 + k * 92, 230, 86, 26 },
                   "Replace the whole sound with a plain starting point of this kind. One step: Undo brings the old sound back");
        }
        // Phase 25, the preset randomizer.
        b.add (Widget::button, "random.go", "Randomize", { 700, 230, 130, 26 },
               "Turn the smooth tone controls by random amounts, each no further than the slider says. One step: Undo brings the old sound back");
        b.add (Widget::amountSlider, "random.amount", "Amount", { 842, 230, 542, 26 },
               "The furthest one press may turn any knob, as a share of its whole travel: 0.1% to 50%. Level, pitch, switches and lists are never changed");
        b.add (Widget::readout, "library.path", "Folder", { 16, 262, 1368, 18 }, "Where Save puts presets");
        b.add (Widget::readout, "library.count", "Presets", { 16, 282, 1368, 18 });
        b.add (Widget::presetList, "library.list", "Presets", { 16, 304, 1368, 19 * presetRowHeight },
               "Click a name to load it. Delete and rename files in the file manager");

        // ---------------- Output page: the multiband compressor, the last stage (no limiter after it)
        b.page = Page::output;
        b.beginPanel ("OUTPUT MULTIBAND COMPRESSOR, THE FINAL STAGE: ALL LAYERS", { 8, 100, 1384, 672 });
        b.toggle ("global_mb_on", "Multiband", { 16, 128, 150, 30 });
        b.control (Widget::segmented, "global_mb_mode", "Multiband mode", { 180, 128, 220, 30 }, { "Auto", "Manual" });
        b.add (Widget::heading, "mb.note.mode",
               "Auto: your threshold, ratio and timing on every band, plus a peak catch at 0 dBFS. Manual: the compressor only.",
               { 414, 128, 970, 30 });
        {
            const std::pair<const char*, const char*> mbKnobs[] = {
                { "global_mb_threshold", "Threshold" }, { "global_mb_ratio", "Ratio" }, { "global_mb_knee", "Knee" },
                { "global_mb_attack", "Attack" }, { "global_mb_release", "Release" }, { "global_mb_mix", "Dry/Wet" },
                { "global_mb_bass", "Bass optimize" }, { "global_mb_warmth", "Analog warmth" } };
            int k = 0;
            for (const auto& [id, label] : mbKnobs)
                b.knob (id, label, { 16 + 104 * k++, 170, 96, 100 });
        }
        b.add (Widget::peakMeter, "mb.output", "Output peak", { 856, 176, 528, 30 },
               "The final output peak, in dBFS. There is no limiter after the multiband, so it can go above 0 dBFS. Moves only while this window is open");
        b.add (Widget::heading, "mb.note.ceiling",
               "Auto aims at 0 dBFS. No limiter follows: below 100% Dry/Wet, peaks can pass 0 dBFS.",
               { 856, 214, 528, 24 });
        b.add (Widget::heading, "mb.note.latency",
               "Analog warmth: valve-like harmonics on lows and mids, more when loud or compressing.",
               { 856, 242, 528, 24 });
        b.add (Widget::bandMeter, "mb.meter", "Gain reduction", { 16, 284, 1360, 200 },
               "How far each band is turned down now, in dB. Moves only while this window is open");
        for (int band = 0; band < synth::numMultibandBands; ++band)
        {
            const double hz = synth::MultibandLimiter::centreHz (band);
            char text[16];
            if (hz < 1000.0) std::snprintf (text, sizeof (text), "%.0f Hz", hz);
            else std::snprintf (text, sizeof (text), "%.1f kHz", hz / 1000.0);
            const std::string two = (band < 9 ? "0" : "") + std::to_string (band + 1);
            b.knob ("global_mb_band" + two + "_gain", text, { 16 + band * 85, 496, 80, 90 });
        }
        b.add (Widget::heading, "mb.note.bands",
               "Band gains: an EQ before the compressor, -12 to +12 dB. With every band at 0 dB, warmth at 0% and no reduction, the sound passes unchanged.",
               { 16, 600, 1360, 24 });
        b.add (Widget::heading, "mb.note.project",
               "5 ms lookahead: cuts start before the peak arrives, and the plug-in reports 5 ms more latency. These settings belong to the project, like the output level: presets do not change them. Not judged by ear.",
               { 16, 628, 1360, 24 });

        // ---------------- Status line, on every page
        b.page = Page::common;
        b.panel = -1;
        b.add (Widget::readout, "help", "Help", { 10, 777, 1000, 20 });
        return std::move (b.s);
    }
}

const Screen& screen()
{
    static const Screen s = build();
    return s;
}

int itemIndex (const std::string& key)
{
    const auto& items = screen().items;
    for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].key == key)
            return static_cast<int> (i);
    return -1;
}

Rect scaled (const Rect& r, double scale) noexcept
{
    const auto at = [scale] (int v) { return static_cast<int> (std::lround (v * scale)); };
    return { at (r.x), at (r.y), at (r.right()) - at (r.x), at (r.bottom()) - at (r.y) };
}

double limitScale (double requested, int displayWidth, int displayHeight) noexcept
{
    double s = std::isfinite (requested) ? requested : 1.0;
    double top = maxScale;
    if (displayWidth > 0 && displayHeight > 0)
        top = std::min (top, std::min (static_cast<double> (displayWidth) / designWidth,
                                       static_cast<double> (displayHeight) / designHeight));
    s = std::min (s, top);
    return std::max (s, minScale);
}

int onLayer (int parameter, int layer) noexcept
{
    // For every parameter, the same control on each layer. Made once.
    static const std::vector<std::array<int, synth::numLayers>> map = []
    {
        const auto& table = synth::params::table();
        std::vector<std::array<int, synth::numLayers>> m (table.size());
        for (std::size_t i = 0; i < table.size(); ++i)
            for (int l = 0; l < synth::numLayers; ++l)
            {
                int found = static_cast<int> (i);
                if (table[i].layer >= 0)
                    found = synth::params::indexOf ("l" + std::to_string (l + 1) + table[i].id.substr (2));
                m[i][static_cast<std::size_t> (l)] = found < 0 ? static_cast<int> (i) : found;
            }
        return m;
    }();
    if (parameter < 0 || parameter >= static_cast<int> (map.size()) || layer < 0 || layer >= synth::numLayers)
        return parameter;
    return map[static_cast<std::size_t> (parameter)][static_cast<std::size_t> (layer)];
}

bool padSourceIsUsed (synth::ModSource source, const synth::ParameterValues& v, const synth::RouteTable& routes)
{
    const auto& table = synth::params::table();
    for (std::size_t i = 0; i < table.size(); ++i)
    {
        const auto& info = table[i];
        if (info.field != Field::routeDepth || v[i] == 0.0f)
            continue;
        const auto& route = routes[static_cast<std::size_t> (info.layer)][static_cast<std::size_t> (info.index)];
        if (route.dest != synth::ModDest::none && route.source != synth::ModSource::none
            && (route.source == source || route.via == source))
            return true;
    }
    return false;
}

std::string padReason (int parameter, const synth::ParameterValues& v, const synth::RouteTable& routes)
{
    if (parameter < 0 || parameter >= synth::params::count)
        return {};
    const auto field = synth::params::table()[static_cast<std::size_t> (parameter)].field;
    if (field == Field::padX && ! padSourceIsUsed (synth::ModSource::padX, v, routes))
        return "No effect: no route uses Pad X";
    if (field == Field::padY && ! padSourceIsUsed (synth::ModSource::padY, v, routes))
        return "No effect: no route uses Pad Y";
    return {};
}

std::string inactiveReason (int parameter, const synth::ParameterValues& v)
{
    if (parameter < 0 || parameter >= synth::params::count)
        return {};
    const auto& table = synth::params::table();
    const auto& info = table[static_cast<std::size_t> (parameter)];
    // The value of the sibling parameter with the same index, on the same layer.
    const auto other = [&] (Field field, int index) -> float
    {
        for (std::size_t i = 0; i < table.size(); ++i)
            if (table[i].field == field && table[i].index == index && table[i].layer == info.layer)
                return v[i];
        return 0.0f;
    };
    const int i = info.index;
    // A drawn wave or wavetable takes the place of the analog shapes.
    if (info.field == Field::oscWave || info.field == Field::oscShape || info.field == Field::oscWidth)
        if (other (Field::oscType, i) != 0.0f)
            return "No effect: this oscillator plays its drawn wave (see Wave/FM)";
    // Controls of something that is switched off.
    const auto off = [&] (Field gate, int index, const char* why) -> std::string
    {
        return other (gate, index) == 0.0f ? std::string (why) : std::string();
    };
    switch (info.field)
    {
        case Field::oscPosition:
            if (other (Field::oscType, i) != 2.0f) return "No effect: position works with the Wavetable type";
            break;
        case Field::oscFm:
            return off (Field::oscFmFrom, i, "No effect: choose an FM source");
        case Field::filterFm:
            if (other (Field::filterOn, i) == 0.0f) return "No effect: this filter is off";
            return off (Field::filterFmFrom, 0, "No effect: choose a filter FM source");
        case Field::saturationDrive:
        case Field::saturationMix:
            return off (Field::saturationType, 0, "No effect: saturation is off");
        case Field::tubeSaturation:
        case Field::tubeWarmth:
        case Field::tubeColour:
            return off (Field::tubeType, 0, "No effect: the tube is off");
        case Field::lowPassCutoff:
        case Field::lowPassResonance:
            return off (Field::lowPassOn, 0, "No effect: this low-pass is off");
        case Field::ringFrequency:
        case Field::ringMix:
            return off (Field::ringOn, 0, "No effect: the ring modulator is off");
        case Field::phaserRate:
        case Field::phaserDepth:
        case Field::phaserFeedback:
        case Field::phaserMix:
            return off (Field::phaserOn, 0, "No effect: the phaser is off");
        case Field::delaySync:
        case Field::delayFeedback:
        case Field::delayMix:
            return off (Field::delayOn, 0, "No effect: the delay is off");
        case Field::delayTime:
            if (other (Field::delayOn, 0) == 0.0f) return "No effect: the delay is off";
            if (other (Field::delaySync, 0) == 1.0f) return "No effect: sync is on, so Length sets the time";
            break;
        case Field::delayDivision:
            if (other (Field::delayOn, 0) == 0.0f) return "No effect: the delay is off";
            if (other (Field::delaySync, 0) == 0.0f) return "No effect: turn sync on to use Length";
            break;
        case Field::delayLowCut:
        case Field::delayHighCut:
            return off (Field::delayOn, 0, "No effect: the delay is off");
        case Field::delay2Sync:
        case Field::delay2Feedback:
        case Field::delay2Mix:
        case Field::delay2LowCut:
        case Field::delay2HighCut:
        case Field::delay2PingPong:
        case Field::delay2ModRate:
        case Field::delay2ModDepth:
        case Field::delay2Duck:
            return off (Field::delay2On, 0, "No effect: delay 2 is off");
        case Field::delay2Time:
            if (other (Field::delay2On, 0) == 0.0f) return "No effect: delay 2 is off";
            if (other (Field::delay2Sync, 0) == 1.0f) return "No effect: sync is on, so Length sets the time";
            break;
        case Field::delay2Division:
            if (other (Field::delay2On, 0) == 0.0f) return "No effect: delay 2 is off";
            if (other (Field::delay2Sync, 0) == 0.0f) return "No effect: turn sync on to use Length";
            break;
        case Field::chorusMode:
        case Field::chorusRate:
        case Field::chorusDepth:
        case Field::chorusFeedback:
        case Field::chorusMix:
            return off (Field::chorusOn, 0, "No effect: the chorus is off");
        case Field::arpMode:
        case Field::arpRate:
        case Field::arpOctaves:
        case Field::arpGate:
        case Field::arpHold:
        case Field::arpLength:
            return off (Field::arpOn, 0, "No effect: the arpeggiator is off");
        case Field::arpStep:
            if (other (Field::arpOn, 0) == 0.0f) return "No effect: the arpeggiator is off";
            if (static_cast<float> (i) >= other (Field::arpLength, 0)) return "No effect: past the lane's length";
            break;
        case Field::reverbType:
        case Field::reverbDecay:
            if (other (Field::reverbOn, 0) == 0.0f) return "No effect: reverb is off";
            if (other (Field::reverbEngine, 0) == 1.0f) return "No effect: the IR engine plays the chosen impulse";
            break;
        case Field::reverbImpulse:
            if (other (Field::reverbOn, 0) == 0.0f) return "No effect: reverb is off";
            if (other (Field::reverbEngine, 0) == 0.0f) return "No effect: choose the IR engine to use an impulse";
            break;
        case Field::reverbMix:
        case Field::reverbEngine:
        case Field::reverbLowCut:
        case Field::reverbHighCut:
            return off (Field::reverbOn, 0, "No effect: reverb is off");
        case Field::sequencerMode:
        case Field::sequencerSteps:
        case Field::sequencerRate:
        case Field::sequencerGate:
        case Field::sequencerSlew:
        case Field::sequencerKeyTranspose:
            return off (Field::sequencerOn, 0, "No effect: the sequencer is off");
        case Field::stepTranspose:
        case Field::stepGate:
        case Field::stepSnapshot:
            if (other (Field::sequencerOn, 0) == 0.0f) return "No effect: the sequencer is off";
            if (static_cast<float> (i) >= other (Field::sequencerSteps, 0)) return "No effect: past the number of steps";
            break;
        case Field::oscShape:
            if (other (Field::oscWave, i) != 0.0f) return "No effect: shape applies to the triangle wave only";
            break;
        case Field::oscWidth:
            if (other (Field::oscWave, i) != 2.0f) return "No effect: width applies to the pulse wave only";
            break;
        case Field::svfMode:
        case Field::filterCutoff:
        case Field::filterResonance:
        case Field::filterKeyTracking:
        case Field::filterEnvelope:
        {
            const int filter = info.field == Field::svfMode ? 0 : i;
            if (other (Field::filterOn, filter) == 0.0f) return "No effect: this filter is off";
            break;
        }
        case Field::filterRouting:
            if (other (Field::filterOn, 0) == 0.0f || other (Field::filterOn, 1) == 0.0f)
                return "No effect: routing matters only when both filters are on";
            break;
        case Field::lfoRate:
            if (other (Field::lfoSync, i) == 1.0f) return "No effect: tempo sync is on, so Length sets the speed";
            break;
        case Field::lfoDivision:
            if (other (Field::lfoSync, i) == 0.0f) return "No effect: turn tempo sync on to use Length";
            break;
        case Field::detune:
            if (other (Field::unison, 0) <= 1.0f) return "No effect: detune needs unison of 2 or more";
            break;
        case Field::multibandMode:
        case Field::multibandWarmth:
        case Field::multibandKnee:
        case Field::multibandMix:
        case Field::multibandBandGain:
            return off (Field::multibandOn, 0, "No effect: the multiband is off");
        case Field::multibandThreshold:
        case Field::multibandRatio:
        case Field::multibandAttack:
        case Field::multibandRelease:
            if (other (Field::multibandOn, 0) == 0.0f) return "No effect: the multiband is off";
            break;
        case Field::multibandBass:
            if (other (Field::multibandOn, 0) == 0.0f) return "No effect: the multiband is off";
            if (other (Field::multibandMode, 0) == 1.0f) return "No effect: Bass optimize works in Auto only";
            break;
        default:
            break;
    }
    return {};
}
} // namespace ui
