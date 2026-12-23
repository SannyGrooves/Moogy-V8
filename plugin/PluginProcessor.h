#pragma once
// The JUCE adapter around the framework-free engine: parameters, MIDI, tempo, bypass and
// the saved session (docs/PHASE_2_PLAN.md).
//
// Threads. processBlock and processBlockBypassed are the audio thread. prepareToPlay,
// reset and releaseResources never run while those do. Everything under "Screen and
// session" may be called from any other thread.
#include <juce_audio_processors/juce_audio_processors.h>

#include "ImpulseLoader.h"
#include "PresetFiles.h"
#include "synth/Factory.h"
#include "SessionState.h"
#include "SynthParameter.h"
#include "synth/M1pImport.h"
#include "synth/PatchExchange.h"
#include "synth/SynthEngine.h"
#include "ui/History.h"
#include "ui/Randomizer.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

class SynthProcessor final : public juce::AudioProcessor,
                             private juce::Timer
{
public:
    // The engine's delay in every mode (choice C of the Phase 2 plan). The reported latency
    // adds the output multiband's lookahead: 5 ms at the host rate.
    static constexpr int reportedLatencySamples = 18;

    SynthProcessor();
    ~SynthProcessor() override;

    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                       { return true; }

    const juce::String getName() const override           { return JucePlugin_Name; }
    bool acceptsMidi() const override                     { return true; }
    bool producesMidi() const override                    { return false; }
    bool isMidiEffect() const override                    { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override                         { return 1; }
    int getCurrentProgram() override                      { return 0; }
    void setCurrentProgram (int) override                 {}
    const juce::String getProgramName (int) override      { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---------------- Screen and session
    SynthParameter& parameter (int index) noexcept        { return *parameters[static_cast<std::size_t> (index)]; }
    synth::ParameterValues currentValues() const noexcept;
    session::Data currentSession() const;
    int voicePool() const;
    void setVoicePool (int voices);                       // 8, 16 or 32
    bool offlineFourTimes() const;
    void setOfflineFourTimes (bool);                      // used from the next offline prepare
    double screenScale() const;
    void setScreenScale (double);
    int routeCount() const;
    juce::String loadMessage() const;                     // the newest message, or empty
    int messageNumber() const;                            // goes up with every new message

    // ---------------- Changes made on the screen. Each is one undo step (PHASE_3_PLAN.md
    // section 3). Host automation and the host's own controls do not come through here.
    void beginEdit (int parameterIndex);                  // a drag starts
    void continueEdit (int parameterIndex, float position);
    void endEdit (int parameterIndex);                    // the drag ends: one step
    // A whole change at once. `mergeable` is for wheel notches and arrow keys.
    void editParameter (int parameterIndex, float position, bool mergeable = false, double seconds = 0.0);

    // ---------------- F22: the X/Y pad. One drag is one undo step for both axes, and one
    // host gesture for each. Positions are 0 to 1 of each control's travel.
    void beginPadDrag();
    void continuePadDrag (float positionX, float positionY);
    void endPadDrag (const juce::String& stepName = "XY pad");

    // ---------------- F22: the on-screen wheels. They act like the MIDI wheels from the
    // start of the next block. Not saved and not undoable. Ignored while bypassed.
    void setPitchWheel (float value) noexcept;            // -1 to 1; 0 is the centre
    void setModWheel (float value) noexcept;              // 0 to 1

    // ---------------- F22: MIDI CC learn (PHASE_22_24_PLAN.md). Mappings are saved with
    // the project, never with presets, and are not undo steps.
    void startLearn (int parameterIndex);                 // the next usable CC moves this control
    void cancelLearn();
    int learnTarget() const;                              // the control waiting, or -1
    synth::controllers::Table controllerMappings() const;
    synth::controllers::AddResult addMapping (const synth::controllers::Mapping&);
    bool removeMapping (int parameterIndex);
    void clearMappings();
    juce::String controllerReport() const;                // what the last change did, or empty
    // The screen thread's share of the work: finishes a learn, and tells the host about
    // controls a controller has moved. The processor's own timer calls it; so do the
    // editor and the tests. Never from the audio thread.
    void deliverControllerChanges();

    // ---------------- Routes, layer 0 to 2, slots 0 to 63 (the editor shows 1 to 64)
    synth::RouteIdentity route (int slot, int layer = 0) const;
    synth::RouteTable routeTable() const;                 // every layer
    int lowestFreeRouteSlot (int layer = 0) const;        // -1 when all 64 are used
    static int routeDepthParameter (int slot, int layer = 0);     // the depth parameter's index
    bool addRoute (int slot, synth::RouteIdentity, int layer = 0, float depthPercent = 0.0f);
    bool changeRoute (int slot, synth::RouteIdentity, int layer = 0);    // the depth stays
    bool removeRoute (int slot, int layer = 0);           // sets the depth to 0%

    // ---------------- Waves (F11) and snapshots (F18). Layer, oscillator and snapshot
    // count from 0. Each change is one undo step. A null wave is the plain sine.
    std::shared_ptr<const synth::WaveData> wave (int layer, int oscillator) const;
    synth::SoundData soundData() const;
    // `typeToSet` -1 keeps the oscillator's type; 1 sets Drawn and 2 Wavetable.
    bool setWave (int layer, int oscillator, std::shared_ptr<const synth::WaveData>, int typeToSet,
                  const juce::String& stepName);
    bool importWavetable (int layer, int oscillator, const juce::File&);     // reads a file
    bool captureSnapshot (int index);                     // from the controls as they are now
    bool clearSnapshot (int index);
    bool snapshotCaptured (int index) const;
    // Frees wave tables the audio side has finished with. The editor calls it on its timer.
    void releaseRetiredWaves();
    int retiredWaveCount() const;

    // ---------------- The live picture (Phase 4). One reader: the editor.
    void setDisplayState (bool visible, int layer) noexcept;
    bool readDisplay (synth::DisplaySnapshot&) noexcept;  // false: nothing new

    // ---------------- Presets. These read and write files: never call them from audio.
    juce::File presetFolder() const;
    void setPresetFolder (const juce::File&);             // for tests
    juce::String presetName() const;                      // empty: Init
    bool presetModified() const;
    juce::File presetFile() const;                        // the file it came from, or none
    // A .polypreset, .xml or .m1p file. `m1pSynth` (1 to 3) says which synth of a .m1p
    // file to convert; 0 means the one used last (at first, synth 1).
    bool loadPreset (const juce::String& listedName, int m1pSynth = 0);    // from the preset folder
    bool loadPresetFile (const juce::File&, int m1pSynth = 0);             // from anywhere
    bool stepPreset (int direction);                      // +1 Next, -1 Previous
    bool loadFactory (const juce::String& id);            // a factory sound (F20), one undo step
    juce::String presetFactoryId() const;                 // the factory sound loaded, or empty
    // F21: one of the six starters, replacing the whole sound. One undo step.
    bool loadStarter (synth::factory::Kind);
    // Phase 25. Turns the smooth tone controls, each by at most the amount, as one undo
    // step. False if nothing could be changed. The seed is for tests.
    bool randomizeSound();
    bool randomizeSound (std::uint32_t seed);
    double randomizeAmount() const;                       // 0.001 to 0.5; not saved
    void setRandomizeAmount (double);
    void initPatch();
    // One synth (1 to 3) of a .m1p file, read only (docs/M1P_IMPORT_PLAN.md). One undo step.
    // The same as loading it as a preset, but the file need not end in .m1p.
    bool importM1p (const juce::File&, int synthNumber);
    std::vector<synth::m1p::Entry> importReport() const;  // of the last import that worked
    juce::String importSummary() const;                   // empty before the first one
    enum class SaveOutcome { saved, needsConfirmation, failed };
    SaveOutcome savePreset (const juce::String& name, bool replaceConfirmed,
                            const presets::WriteFaults* = nullptr);

    // ---------------- Undo and redo. They do nothing during a drag.
    bool undo();
    bool redo();
    bool canUndo() const;
    bool canRedo() const;
    juce::String undoName() const;
    juce::String redoName() const;

    // What the audio side is doing, for the screen.
    float tempoShown() const noexcept                     { return shownTempo.load(); }
    bool tempoComesFromHost() const noexcept              { return hostTempo.load(); }
    synth::ClockSource clockInUse() const noexcept        { return static_cast<synth::ClockSource> (shownClock.load()); }
    bool midiClockPresent() const noexcept                { return shownMidiClock.load(); }
    int voicesPlaying() const noexcept                    { return playing.load(); }
    int oversamplingInUse() const noexcept                { return factorInUse.load(); }
    double preparedRate() const noexcept                  { return rate.load(); }
    bool rateIsSupported() const noexcept                 { return rateSupported.load(); }

    const synth::SynthEngine& engineForTests() const noexcept { return engine; }

    // ---------------- The IR reverb's impulses (1.3, D069): folder, list and loading.
    ImpulseLoader& impulses() noexcept                    { return *impulseLoader; }

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void pickUpControls() noexcept;                       // audio side
    void publishSessionLocked();                          // caller holds stateLock

    using Values = std::vector<std::pair<int, float>>;    // parameter index, plain value
    // Writes values and routes so that the audio thread sees all of it or none of it.
    // Returns the parameters that changed. Caller holds stateLock.
    std::vector<int> writeSoundLocked (const Values&, const synth::RouteTable* routes, bool soundSwitch,
                                       const synth::SoundData* nextSound = nullptr);
    void setSoundDataLocked (const synth::SoundData&);    // builds the changed tables
    void releaseRetiredWavesLocked();
    // Tells the host, after stateLock is released. `touch`: wrap each in a touch gesture.
    void announce (const std::vector<int>& changed, bool touch);
    void markProjectChanged();
    void setMessageLocked (const juce::String&);
    void setMessage (const juce::String&);
    bool modifiedLocked() const;
    bool applyRoute (int slot, int layer, synth::RouteIdentity, bool setDepth, float depthPercent, const char* verb);
    bool setSnapshot (int index, const synth::Snapshot&, const juce::String& stepName);
    // `from` is what the sound came from: a file's full path, "factory:<id>" or empty.
    void applyPresetSound (const synth::ParameterValues&, const synth::RouteTable&, const synth::SoundData&,
                           const juce::String& name, const juce::String& stepName, const juce::String& from = {},
                           bool savedAsIs = true);
    static juce::String nameFromFile (const juce::File&);
    bool finishPresetLoad (presets::ReadResult, const juce::String& name, const juce::File&);
    bool takeStep (bool redoing);
    session::Data currentSessionLocked() const;
    void render (juce::AudioBuffer<float>&, const juce::MidiBuffer*) noexcept;
    void readTempo() noexcept;
    void timerCallback() override                         { deliverControllerChanges(); wakeImpulseLoader(); }
    void ensureTimer();
    void wakeImpulseLoader();                             // when the IR settings change
    float lastImpulseSetting = -1.0f;                      // message thread only
    // Audio side. True if the message was a mapped or learned controller.
    bool takeController (const std::uint8_t* data, int size, std::int64_t at) noexcept;
    bool applyControllers() noexcept;                     // false: a load is writing; try later
    void publishControlsLocked();

    const std::vector<synth::params::Info>& table;        // built here, before any audio
    std::atomic<std::uint32_t> parameterChanges { 0 };
    std::array<SynthParameter*, synth::params::count> parameters {};
    juce::AudioProcessorValueTreeState state;             // D013

    // Guarded by stateLock. The audio thread never takes it.
    juce::CriticalSection stateLock;
    juce::ValueTree routeTree { "Routes" };               // versioned (D013)
    int pool = 16;
    bool offline4x = false;
    double scale = 1.0;
    std::atomic<double> randomAmount { ui::defaultRandomAmount };
    unsigned revision = 0;
    juce::MemoryBlock newerBytes;                         // a newer version's session, kept as it came
    std::uint32_t changesWhenKept = 0;
    juce::String message;
    int messageCount = 0;
    unsigned soundNumber = 0;                             // preset loads and Inits
    ui::History history;
    ui::PresetMark mark;
    juce::File folder;
    std::vector<synth::m1p::Entry> lastImport;
    juce::String lastImportSummary;
    int lastM1pSynth = 1;
    struct Edit { int index; float before; unsigned epoch; };
    std::vector<Edit> edits;                              // drags in progress
    unsigned historyEpoch = 0;                            // up with every project load

    // Waves and snapshots (guarded by stateLock). `tables` are what the audio side is
    // told to read; a replaced one waits in `retired` until it can no longer be in use.
    synth::SoundData sound;
    std::shared_ptr<const synth::WaveTable> sineTable;
    std::array<std::shared_ptr<const synth::WaveTable>, synth::numWaveSlots> tables;
    struct Retired { std::shared_ptr<const synth::WaveTable> table; unsigned revision; std::int64_t acknowledgedAt; };
    std::vector<Retired> retired;
    std::atomic<unsigned> revisionInUse { 0 };            // written by the audio side
    std::atomic<std::int64_t> samplesRendered { 0 };

    // F22. `controls`, `learnWanted` and `report` are guarded by stateLock.
    synth::controllers::Table controls {};
    int learnWanted = -1;
    juce::String report;
    std::atomic<int> learnArmed { -1 };                   // read by the audio side
    std::atomic<int> learnCaptured { -1 };                // parameter, channel and CC in one number
    std::array<std::atomic<std::uint32_t>, (synth::params::count + 31) / 32> movedByController {};
    std::atomic<int> screenPitch { -1 }, screenMod { -1 };   // MIDI values waiting, or -1
    // Audio side only.
    struct Pending { int parameter = 0, value = 0; };
    std::array<Pending, synth::controllers::maximumMappings> pending {};
    int pendingCount = 0;
    std::int64_t pendingSince = 0, nextControllerTime = 0, controllerClock = 0;
    synth::controllers::Table audioControls {};
    unsigned appliedLoadNumber = 0;

    synth::TripleBuffer<synth::DisplaySnapshot> displayExchange;
    std::atomic<bool> displayWanted { false };
    std::atomic<int> displayLayer { 0 };
    std::uint32_t displayCount = 0;                       // audio side
    std::atomic<int> shownClock { 0 };
    std::atomic<bool> shownMidiClock { false };

    // To the audio thread without locks. `loadSequence` is odd while a load is writing;
    // the audio thread then keeps what it had, so it never plays half a session.
    synth::TripleBuffer<synth::AudioSession> sessionExchange;
    std::atomic<std::uint32_t> loadSequence { 0 };

    // Set once in the constructor, for getTailLengthSeconds().
    struct TailControls { int on, release, delayOn, delaySync, delayTime, delayDivision, delayFeedback,
                          delay2On, delay2Sync, delay2Time, delay2Division, delay2Feedback; };
    std::array<TailControls, synth::numLayers> tailControls {};
    int reverbOnControl = 0, reverbDecayControl = 0;

    // Audio side only.
    synth::SynthEngine engine;
    synth::ParameterValues appliedValues {}, readValues {};
    unsigned appliedRevision = 0, appliedSoundNumber = 0;
    bool engineIsFresh = true;
    bool patchIsCurrent = false;
    synth::Patch scratch;

    std::atomic<float> shownTempo { 120.0f };
    std::atomic<bool> hostTempo { false }, rateSupported { true };
    std::atomic<int> playing { 0 }, factorInUse { 2 };
    std::atomic<double> rate { 0.0 };

    // Last, so it stops before anything it reads is destroyed.
    int reverbEngineControl = 0, reverbImpulseControl = 0;
    std::unique_ptr<ImpulseLoader> impulseLoader;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthProcessor)
};
