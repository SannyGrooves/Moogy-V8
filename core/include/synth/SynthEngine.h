#pragma once
// The JUCE-free synth engine: F01 to F05. (The F28 limiter was removed in 1.3: the output
// multiband compressor is the last stage.)
//
// Threads: publishPatch() is called by ONE control thread. Everything else except
// prepare() is called by the audio thread and does not allocate, lock or do I/O.
// prepare() must not run while any other method is running.
#include <cstddef>
#include "synth/Clock.h"
#include "synth/Decimator.h"
#include "synth/Effects.h"
#include "synth/Performer.h"
#include "synth/Reverb.h"
#include "synth/Telemetry.h"
#include "synth/LayerState.h"
#include "synth/OutputStage.h"
#include "synth/PatchExchange.h"
#include "synth/Voice.h"

#include <array>
#include <cstdint>

namespace synth
{
class SynthEngine : private NoteSink
{
public:
    static constexpr int    fadeSlots = 32;
    static constexpr int    totalVoices = maxPool + fadeSlots;
    static constexpr double fadeSeconds = 0.003;     // steal, mode change, pool change, CC 120
    static constexpr double rampSeconds = 0.005;     // control smoothing

    static constexpr double minSupportedRate = 44100.0, maxSupportedRate = 192000.0;
    static constexpr double minSafeRate = 8000.0, maxSafeRate = 768000.0;

    struct Options
    {
        int oversampling = 2;                                      // 2 or 4
        DecimatorType decimator = DecimatorType::linearPhaseFir;
        // If larger than the natural latency, the output is delayed to exactly this many
        // samples, so that 2x and 4x can report the same figure.
        int fixedLatencySamples = 0;
    };

    struct Statistics
    {
        std::uint64_t voiceFaults = 0;       // non-finite voice output; the voice was reset
        std::uint64_t outputFaults = 0;      // non-finite value caught at the output
        std::uint64_t fadeOverflows = 0;     // all fade slots were busy
    };

    // Reserves effect memory: not for the audio thread.
    void prepare (double hostSampleRate, const Options& options);
    void prepare (double hostSampleRate) { prepare (hostSampleRate, Options()); }
    void reset() noexcept;                       // immediate silence; forgets notes and controllers

    void publishPatch (const Patch&) noexcept;   // control thread
    // Audio thread: apply a patch now. Do not mix with publishPatch in one engine.
    void setPatch (const Patch&) noexcept;

    // Audio thread. A sound switch, used when a preset is loaded (docs/PHASE_3_PLAN.md
    // section 2). Sounding voices fade out over 3 ms with the OLD settings, then the new
    // patch applies at once. With nothing sounding it applies immediately. Held-note and
    // glide memory are cleared; pedal, wheel, bend and aftertouch are kept. MIDI that
    // arrives during the fade is queued and then processed in order. If the queue fills,
    // the switch finishes at once. While switching, setPatch only replaces the waiting patch.
    static constexpr int switchQueueSize = 256;
    void switchPatch (const Patch&) noexcept;
    bool isSwitching() const noexcept            { return switching; }

    // Audio thread. Host bypass for an instrument: the output fades to zero over 3 ms,
    // then notes, tails, pedal and controllers are cleared and the output is exactly zero.
    // MIDI is ignored from the request until bypass ends and the fade has finished.
    void setBypassed (bool shouldBeBypassed) noexcept;
    bool isBypassSilent() const noexcept         { return bypass == Bypass::silent; }
    void setTempo (double bpm) noexcept;         // audio thread; the host's tempo; ignored if not finite
    // F19: the host's tempo and transport, once at the start of each block.
    void setHostTransport (bool hasTempo, double bpm, bool playing, bool hasPosition, double quarters) noexcept;
    const Clock& clock() const noexcept          { return timeSource; }

    // Phase 4. Audio thread: fills a picture of `layer` for the screen.
    void describe (int layer, DisplaySnapshot&) const noexcept;
    // Audio thread: whether the output meters are being held for the screen.
    void setDisplayHold (bool shouldHold) noexcept;

    // One raw MIDI message, all channels.
    void handleMidi (const std::uint8_t* data, int size) noexcept;
    void noteOn (int note, int velocity) noexcept;
    void noteOff (int note) noexcept;
    void allNotesOff() noexcept;                 // releases; respects the sustain pedal
    void allSoundOff() noexcept;                 // 3 ms fade of everything

    // Overwrites both buffers (either may be null). Any length >= 0.
    void render (float* left, float* right, int numSamples) noexcept;

    int latencySamples() const noexcept       { return latency; }
    bool isPrepared() const noexcept          { return prepared; }
    bool isSampleRateSupported() const noexcept { return supported; }
    double processingRate() const noexcept    { return internalRate; }
    double currentTempo() const noexcept      { return timeSource.tempo(); }
    const Statistics& statistics() const noexcept { return stats; }

    // Inspection, for tests. Audio thread only.
    const Patch& patch() const noexcept          { return currentPatch; }
    int activeVoiceCount() const noexcept;
    int fadingVoiceCount() const noexcept;
    int activeVoiceCount (int layer, int note) const noexcept;
    const Voice& voice (int index) const noexcept { return voices[static_cast<std::size_t> (index)]; }
    void injectVoiceFaultForTest() noexcept;
    const Arpeggiator& arpeggiator (int layer) const noexcept { return arps[static_cast<std::size_t> (layer)]; }
    const Sequencer& sequencer() const noexcept              { return steps; }
    const HostRateEffects& hostEffects (int layer) const noexcept { return hostFx[static_cast<std::size_t> (layer)]; }
    int activeSnapshot() const noexcept                      { return snapshotInUse; }
    bool reverbHasTail() const noexcept                      { return reverb.hasTail(); }
    const Reverb& masterReverb() const noexcept              { return reverb; }
    // The IR reverb's impulse, from the plug-in's loading thread (never the audio thread):
    // offer a new one built for the prepared rate; take back the one it replaced, to delete.
    void offerImpulse (std::unique_ptr<ImpulseResponse> ir) noexcept { reverb.offerImpulse (std::move (ir)); }
    std::unique_ptr<ImpulseResponse> takeRetiredImpulse() noexcept   { return reverb.takeRetiredImpulse(); }

private:
    enum class Bypass { off, fading, silent };

    void clearSound() noexcept;
    bool ignoringMidi() const noexcept           { return bypassRequested || bypass != Bypass::off; }
    void pickUpPatch() noexcept;
    void applyPatch (const Patch&, bool immediately) noexcept;
    void applyPatch (const Patch&, bool immediately, bool snapOutputLevel) noexcept;
    void finishSwitch() noexcept;
    void armSettle() noexcept;
    bool queueDuringSwitch (int status, int data1, int data2) noexcept;
    void controlChange (int controller, int value) noexcept;
    void setSustainPedal (bool down) noexcept;
    void letGo (Voice&) noexcept;                // key released: pedal-hold or release
    void releaseVoice (Voice&) noexcept;
    void fadeVoice (Voice&) noexcept;
    void fadeAll() noexcept;
    void fadeLayer (int layer) noexcept;
    bool stealOneGroup (std::uint64_t protectedGroup) noexcept;
    Voice* freeVoice() noexcept;
    long glideSamples (int layer) const noexcept;
    // Notes after the keyboard: the arpeggiators and the voices.
    struct Routed { std::uint8_t direct = 0, arp = 0; bool sequencer = false; };
    void keyboardOn (int note, int velocity) noexcept;
    void keyboardOff (int note) noexcept;
    Routed distribute (int note, int velocity) noexcept;
    void undistribute (int note, Routed) noexcept;
    void startNotes (int note, int velocity, unsigned layerMask) noexcept;
    void stopNotes (int note, unsigned layerMask, bool pedalApplies) noexcept;
    void performerNoteOn (int note, int velocity, unsigned layerMask) noexcept override;
    void performerNoteOff (int note, unsigned layerMask) noexcept override;
    void perform() noexcept;
    void stopSequencerNote() noexcept;
    void releaseAllPerformerNotes() noexcept;
    void resetPerformer() noexcept;
    void setSnapshot (int which, int samples) noexcept;
    void applyLayers (int samples) noexcept;
    bool usesPerformer() const noexcept;
    void renderOne (float& left, float& right) noexcept;

    PatchExchange exchange;
    std::array<LayerState, numLayers> layers {};
    std::array<VoiceFrame, totalVoices> frames {};        // working space for renderOne
    std::array<Voice, totalVoices> voices {};
    std::array<Decimator, numLayers> decimateLeft {}, decimateRight {};
    std::array<int, numLayers> tail {};
    OutputStage output;
    GlobalSources globals;
    Ramp modWheel, pitchBend, channelPressure, bendRange;
    Ramp padX, padY;
    std::array<float, 128> polyPressure {};

    std::array<NoteList, numLayers> held {};     // notes down in each layer, oldest first
    std::array<Routed, 128> keyRoute {};         // where each physical key was sent
    NoteList sequencerKeys;
    Routed sequencerRoute {};
    std::array<Arpeggiator, numLayers> arps {};
    Sequencer steps;
    int sequencerNote = -1, snapshotInUse = 0;
    double sequencerNoteLeft = 0.0;

    Clock timeSource;
    std::array<VoiceRateEffects, numLayers> voiceFx {};
    std::array<HostRateEffects, numLayers> hostFx {};
    std::array<int, numLayers> effectQuiet {};
    std::array<bool, numLayers> effectLive {};
    std::array<Ramp, numLayers> mixLeft {}, mixRight {};
    Reverb reverb;
    double holdRise = 1.0;
    std::array<double, numMultibandBands> multibandHold {};    // dB of reduction
    double outputPeakHold = 0.0, holdFallDb = 0.0;
    bool holdDisplay = false;
    std::array<int, numLayers> lastNote {};
    bool pedalDown = false;

    Statistics stats;
    std::uint64_t serial = 0, seedCounter = 0;
    int pool = 16, factor = 2, latency = 0, rampSamples = 480, fadeSamples = 288;
    double hostRate = 0.0, internalRate = 0.0;
    DecimatorType decimatorType = DecimatorType::linearPhaseFir;
    bool prepared = false, supported = false;
    Bypass bypass = Bypass::off;
    bool bypassRequested = false;
    int bypassLength = 144, bypassLeft = 0;
    double bypassCurve = 1.0, bypassRatio = 1.0;
    Patch currentPatch {}, incomingPatch {};

    // Sound switch. Fixed size: no allocation on the audio thread.
    struct QueuedMidi { std::array<std::uint8_t, 3> data {}; std::uint8_t size = 0; };
    std::array<QueuedMidi, switchQueueSize> switchQueue {};
    Patch switchTarget {};
    int switchQueued = 0, switchSamplesLeft = 0;
    int settleSamplesLeft = 0;
    bool settlePending = false;           // armSettle(): waiting for a fade of everything to end
    bool switching = false, switchWaitsForBypass = false;
};
} // namespace synth
