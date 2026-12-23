#include "PluginProcessor.h"

#include "Library.h"
#include "PluginEditor.h"

#include "ui/PresetNames.h"

#include <algorithm>

namespace
{
    const juce::Identifier versionProperty ("version"), routeType ("Route"),
        layerProperty ("layer"), slotProperty ("slot"), sourceProperty ("source"),
        destProperty ("dest"), viaProperty ("via");

    void storeRoutes (juce::ValueTree& tree, const synth::RouteTable& routes)
    {
        tree.removeAllChildren (nullptr);
        for (int l = 0; l < synth::numLayers; ++l)
            for (int r = 0; r < synth::numRoutes; ++r)
            {
                const auto& route = routes[static_cast<std::size_t> (l)][static_cast<std::size_t> (r)];
                if (! route.isUsed())
                    continue;
                juce::ValueTree child (routeType);
                child.setProperty (layerProperty, l, nullptr);
                child.setProperty (slotProperty, r, nullptr);
                child.setProperty (sourceProperty, static_cast<int> (route.source), nullptr);
                child.setProperty (destProperty, static_cast<int> (route.dest), nullptr);
                child.setProperty (viaProperty, static_cast<int> (route.via), nullptr);
                tree.appendChild (child, nullptr);
            }
    }

    // The tree is only ever written by storeRoutes.
    synth::RouteTable readRoutes (const juce::ValueTree& tree)
    {
        synth::RouteTable routes {};
        for (const auto& child : tree)
        {
            auto& route = routes[static_cast<std::size_t> (static_cast<int> (child[layerProperty]))]
                                [static_cast<std::size_t> (static_cast<int> (child[slotProperty]))];
            route.source = static_cast<synth::ModSource> (static_cast<int> (child[sourceProperty]));
            route.dest = static_cast<synth::ModDest> (static_cast<int> (child[destProperty]));
            route.via = static_cast<synth::ModSource> (static_cast<int> (child[viaProperty]));
        }
        return routes;
    }
}

SynthProcessor::SynthProcessor()
    : juce::AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      table (synth::params::table()),
      state (*this, nullptr, "PolySynthParameters", createLayout())
{
    for (int l = 0; l < synth::numLayers; ++l)
    {
        const std::string at = "l" + std::to_string (l + 1) + "_";
        const auto find = [&at] (const char* name) { return synth::params::indexOf (at + name); };
        tailControls[static_cast<std::size_t> (l)] = { find ("on"), find ("env1_release"), find ("delay_on"),
            find ("delay_sync"), find ("delay_time"), find ("delay_division"), find ("delay_feedback"),
            find ("delay2_on"), find ("delay2_sync"), find ("delay2_time"), find ("delay2_division"), find ("delay2_feedback") };
    }
    reverbOnControl = synth::params::indexOf ("global_reverb_on");
    reverbDecayControl = synth::params::indexOf ("global_reverb_decay");
    routeTree.setProperty (versionProperty, 1, nullptr);
    folder = presets::defaultFolder();
    sineTable = synth::WaveTable::build (synth::sineWave());
    tables.fill (sineTable);
    {
        const juce::ScopedLock lock (stateLock);
        publishSessionLocked();
    }
    ensureTimer();

    reverbEngineControl = synth::params::indexOf ("global_reverb_engine");
    reverbImpulseControl = synth::params::indexOf ("global_reverb_ir");
    ImpulseLoader::Hooks hooks;
    const auto plain = [this] (int index)
    {
        return parameters[static_cast<std::size_t> (index)]->plainValue();
    };
    hooks.wanted = [this, plain] { return plain (reverbOnControl) > 0.5f && plain (reverbEngineControl) > 0.5f; };
    hooks.index = [this, plain] { return juce::roundToInt (plain (reverbImpulseControl)) - 1; };
    hooks.rate = [this] { return rate.load(); };
    hooks.offer = [this] (std::unique_ptr<synth::ImpulseResponse> ir) { engine.offerImpulse (std::move (ir)); };
    hooks.takeRetired = [this] { return engine.takeRetiredImpulse(); };
    impulseLoader = std::make_unique<ImpulseLoader> (std::move (hooks));
    // Before prepareToPlay the engine knows no rate. A host that reads the latency this
    // early gets the figure for 48 kHz instead of 0; prepareToPlay sets the exact one.
    setLatencySamples (reportedLatencySamples + synth::MultibandLimiter::lookaheadSamples (48000.0));
}

SynthProcessor::~SynthProcessor()
{
    stopTimer();
    impulseLoader.reset();                            // stops its thread first
}

juce::AudioProcessorValueTreeState::ParameterLayout SynthProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (std::size_t i = 0; i < parameters.size(); ++i)
    {
        auto p = std::make_unique<SynthParameter> (table[i], parameterChanges);
        parameters[i] = p.get();
        layout.add (std::move (p));
    }
    return layout;
}

void SynthProcessor::prepareToPlay (double sampleRate, int)
{
    // The engine has no block-sized buffers, so any block length is safe (D025).
    synth::SynthEngine::Options options;
    options.oversampling = isNonRealtime() && offlineFourTimes() ? 4 : 2;
    options.fixedLatencySamples = reportedLatencySamples;
    engine.prepare (sampleRate, options);
    patchIsCurrent = false;
    engineIsFresh = true;
    pendingCount = 0;
    pendingSince = nextControllerTime = controllerClock = 0;
    pickUpControls();
    setLatencySamples (engine.latencySamples());     // 18 + the multiband lookahead
    {
        // No audio is running, and the engine has just been given the newest patch.
        const juce::ScopedLock lock (stateLock);
        revisionInUse.store (appliedRevision, std::memory_order_release);
        std::vector<Retired> waiting;
        for (auto& r : retired)
            if (r.revision > appliedRevision)
                waiting.push_back (std::move (r));
        retired = std::move (waiting);
    }

    factorInUse = options.oversampling;
    rate = sampleRate;
    rateSupported = engine.isSampleRateSupported();
    playing = 0;
}

void SynthProcessor::releaseResources()
{
    engine.reset();
    playing = 0;
}

void SynthProcessor::reset()
{
    engine.reset();
    playing = 0;
}

bool SynthProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet().isDisabled()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

double SynthProcessor::getTailLengthSeconds() const
{
    // The longest of the layers' releases and delay tails, plus the reverb's decay. The
    // envelope reaches -60 dB at its set time and stops at -80 dB. A host may ask while it
    // processes, so this only reads controls: the names were looked up in the constructor.
    const auto value = [this] (int index)
    {
        return static_cast<double> (parameters[static_cast<std::size_t> (index)]->plainValue());
    };
    double longest = 0.0;
    for (const auto& at : tailControls)
    {
        if (value (at.on) < 0.5)
            continue;
        double tail = 4.0 / 3.0 * value (at.release) + 0.010;
        if (value (at.delayOn) > 0.5)
        {
            int halvings = 0;
            const double time = synth::delaySecondsFor (value (at.delaySync) > 0.5, value (at.delayTime),
                                                        static_cast<int> (value (at.delayDivision)),
                                                        shownTempo.load(), halvings);
            const double feedback = value (at.delayFeedback) / 100.0;
            const double repeats = feedback > 0.001 ? std::ceil (std::log (0.001) / std::log (feedback)) : 0.0;
            tail += time * (1.0 + repeats);
        }
        if (value (at.delay2On) > 0.5)                 // delay 2 runs after delay 1
        {
            int halvings = 0;
            const double time = synth::delay2SecondsFor (value (at.delay2Sync) > 0.5, value (at.delay2Time),
                                                         static_cast<int> (value (at.delay2Division)),
                                                         shownTempo.load(), halvings)
                                + synth::maxDelay2ModMs * 0.001;
            const double feedback = value (at.delay2Feedback) / 100.0;
            const double repeats = feedback > 0.001 ? std::ceil (std::log (0.001) / std::log (feedback)) : 0.0;
            tail += time * (1.0 + repeats);
        }
        longest = std::max (longest, tail);
    }
    if (value (reverbOnControl) > 0.5)               // the IR engine: at most the longest impulse
        longest += value (reverbEngineControl) > 0.5 ? synth::maxImpulseSeconds : value (reverbDecayControl);
    return longest + synth::MultibandLimiter::letGoSeconds;    // the output multiband lets go last
}

// ---------------------------------------------------------------- Audio

// Reads every control once and hands the engine a patch if anything changed.
void SynthProcessor::pickUpControls() noexcept
{
    const auto before = loadSequence.load (std::memory_order_acquire);
    if ((before & 1u) != 0u)
        return;                                       // a session is being written
    for (std::size_t i = 0; i < readValues.size(); ++i)
        readValues[i] = parameters[i]->plainValue();
    sessionExchange.update();
    const synth::AudioSession& latest = sessionExchange.readSlot();
    if (loadSequence.load (std::memory_order_acquire) != before)
        return;                                       // a load started: use none of this

    // A project or preset load overrides controller changes still waiting to be applied.
    if (latest.loadNumber != appliedLoadNumber || latest.soundNumber != appliedSoundNumber)
        pendingCount = 0;
    appliedLoadNumber = latest.loadNumber;
    if (patchIsCurrent && latest.revision == appliedRevision && readValues == appliedValues)
        return;
    audioControls = latest.controls;
    appliedValues = readValues;
    appliedRevision = latest.revision;
    patchIsCurrent = true;
    synth::buildPatch (scratch, table, appliedValues, latest);
    // A preset load or Init is a sound switch. A newly prepared engine has no old sound:
    // it takes everything at once, the output level included.
    if (latest.soundNumber != appliedSoundNumber && ! engineIsFresh)
        engine.switchPatch (scratch);
    else
        engine.setPatch (scratch);
    appliedSoundNumber = latest.soundNumber;
    engineIsFresh = false;
}

void SynthProcessor::readTempo() noexcept
{
    double bpm = 120.0, quarters = 0.0;               // D030
    bool fromHost = false, playingNow = false, hasPosition = false;
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            if (const auto hostBpm = position->getBpm())
                if (std::isfinite (*hostBpm))
                {
                    bpm = *hostBpm;
                    fromHost = true;
                }
            playingNow = position->getIsPlaying();
            if (const auto ppq = position->getPpqPosition())
                if (std::isfinite (*ppq))
                {
                    quarters = *ppq;
                    hasPosition = true;
                }
        }
    engine.setHostTransport (fromHost, bpm, playingNow, hasPosition, quarters);
}

// Renders the block. MIDI messages, if any, take effect at their sample positions.
void SynthProcessor::render (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer* midi) noexcept
{
    buffer.clear();
    const int numSamples = buffer.getNumSamples();
    auto* left  = buffer.getNumChannels() > 0 ? buffer.getWritePointer (0) : nullptr;
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    int position = 0;

    const auto renderUntil = [&] (int end)
    {
        if (end > position)
        {
            engine.render (left != nullptr ? left + position : nullptr,
                           right != nullptr ? right + position : nullptr,
                           end - position);
            position = end;
        }
    };

    // F22: mapped controller changes, at least `controllerSpacing` samples apart.
    constexpr int controllerSpacing = 32;
    const auto applyWaiting = [&] (int before)
    {
        while (pendingCount > 0)
        {
            const auto due = juce::jmax (nextControllerTime, pendingSince) - controllerClock;
            if (due >= before)
                break;
            renderUntil (static_cast<int> (juce::jmax (due, static_cast<std::int64_t> (0))));
            if (! applyControllers())
                break;
            nextControllerTime = controllerClock + position + controllerSpacing;
        }
    };

    // F22: the on-screen wheels, from the start of the block. Bypass throws them away.
    const int wheel = screenMod.exchange (-1, std::memory_order_acq_rel);
    const int bend = screenPitch.exchange (-1, std::memory_order_acq_rel);
    if (midi != nullptr && wheel >= 0)
    {
        const std::uint8_t d[3] { 0xB0, 1, static_cast<std::uint8_t> (wheel) };
        engine.handleMidi (d, 3);
    }
    if (midi != nullptr && bend >= 0)
    {
        const std::uint8_t d[3] { 0xE0, static_cast<std::uint8_t> (bend & 127), static_cast<std::uint8_t> (bend >> 7) };
        engine.handleMidi (d, 3);
    }

    // Raw bytes on purpose: getMessage() can allocate for long SysEx messages.
    if (midi != nullptr)
        for (const auto metadata : *midi)
        {
            const int at = juce::jlimit (0, numSamples, metadata.samplePosition);
            applyWaiting (at);
            renderUntil (at);
            if (! takeController (metadata.data, metadata.numBytes, controllerClock + position))
                engine.handleMidi (metadata.data, metadata.numBytes);
        }

    applyWaiting (numSamples);
    renderUntil (numSamples);
    controllerClock += numSamples;
    playing.store (engine.activeVoiceCount(), std::memory_order_relaxed);

    shownTempo.store (static_cast<float> (engine.currentTempo()), std::memory_order_relaxed);
    shownClock.store (static_cast<int> (engine.clock().inUse()), std::memory_order_relaxed);
    shownMidiClock.store (engine.clock().midiPresent(), std::memory_order_relaxed);
    hostTempo.store (engine.clock().inUse() == synth::ClockSource::host, std::memory_order_relaxed);

    // Wave tables: say which session the engine is playing, then how much has been played.
    samplesRendered.fetch_add (numSamples, std::memory_order_release);
    if (! engine.isSwitching())
        revisionInUse.store (appliedRevision, std::memory_order_release);

    const bool wanted = displayWanted.load (std::memory_order_acquire);
    engine.setDisplayHold (wanted);
    if (wanted)
    {
        auto& picture = displayExchange.writeSlot();
        engine.describe (displayLayer.load (std::memory_order_relaxed), picture);
        picture.counter = ++displayCount;
        displayExchange.publish();
    }
}

bool SynthProcessor::takeController (const std::uint8_t* data, int size, std::int64_t at) noexcept
{
    if (size < 3 || (data[0] & 0xF0) != 0xB0)
        return false;
    const int channel = (data[0] & 0x0F) + 1, controller = data[1] & 127, value = data[2] & 127;
    if (synth::controllers::isReserved (controller))
        return false;
    int armed = learnArmed.load (std::memory_order_acquire);
    if (armed >= 0)
    {
        // This message only teaches: it moves nothing.
        int none = -1;
        if (learnCaptured.compare_exchange_strong (none, (armed << 11) | ((channel - 1) << 7) | controller,
                                                   std::memory_order_acq_rel))
            learnArmed.compare_exchange_strong (armed, -1, std::memory_order_acq_rel);
        return true;
    }
    const int slot = audioControls.indexOf (channel, controller);
    if (slot < 0)
        return false;
    const int parameter = audioControls.items[static_cast<std::size_t> (slot)].parameter;
    for (int i = 0; i < pendingCount; ++i)
        if (pending[static_cast<std::size_t> (i)].parameter == parameter)
        {
            pending[static_cast<std::size_t> (i)].value = value;      // the newest wins
            return true;
        }
    if (pendingCount == 0)
        pendingSince = at;
    if (pendingCount < static_cast<int> (pending.size()))
        pending[static_cast<std::size_t> (pendingCount++)] = { parameter, value };
    return true;
}

// Writes the waiting values into the controls and the engine's patch. The host is told
// later, by deliverControllerChanges on the screen thread.
bool SynthProcessor::applyControllers() noexcept
{
    if ((loadSequence.load (std::memory_order_acquire) & 1u) != 0u || ! patchIsCurrent)
        return false;
    bool changed = false;
    for (int i = 0; i < pendingCount; ++i)
    {
        const auto& next = pending[static_cast<std::size_t> (i)];
        if (audioControls.indexOfParameter (next.parameter) < 0)
            continue;
        const auto index = static_cast<std::size_t> (next.parameter);
        auto& p = *parameters[index];
        if (p.setPlainQuietly (synth::params::fromNormalised (table[index], synth::controllers::positionFor (next.value))))
            movedByController[index / 32].fetch_or (1u << (index % 32), std::memory_order_release);
        const float now = p.plainValue();
        if (appliedValues[index] != now)
        {
            appliedValues[index] = now;
            synth::params::apply (scratch, table[index], now);
            changed = true;
        }
    }
    pendingCount = 0;
    if (changed)
        engine.setPatch (scratch);
    return true;
}

void SynthProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    engine.setBypassed (false);
    readTempo();
    pickUpControls();
    render (buffer, &midi);
    midi.clear();
}

void SynthProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // No dry input: the output fades out, then everything is cleared. MIDI is ignored.
    const juce::ScopedNoDenormals noDenormals;
    engine.setBypassed (true);
    readTempo();
    pickUpControls();
    render (buffer, nullptr);
    midi.clear();
}

// ---------------------------------------------------------------- Screen and session

synth::ParameterValues SynthProcessor::currentValues() const noexcept
{
    synth::ParameterValues v {};
    for (std::size_t i = 0; i < v.size(); ++i)
        v[i] = parameters[i]->plainValue();
    return v;
}

session::Data SynthProcessor::currentSessionLocked() const
{
    session::Data data;
    data.values = currentValues();
    data.routes = readRoutes (routeTree);
    data.sound = sound;
    data.voicePool = pool;
    data.offlineFourTimes = offline4x;
    data.screenScale = scale;
    data.presetName = mark.name;
    data.presetModified = modifiedLocked();
    data.controls = controls;
    return data;
}

session::Data SynthProcessor::currentSession() const
{
    const juce::ScopedLock lock (stateLock);
    return currentSessionLocked();
}

// Only ever called with stateLock held, so the exchange has one writer at a time.
void SynthProcessor::publishSessionLocked()
{
    synth::AudioSession& slot = sessionExchange.writeSlot();
    slot.routes = readRoutes (routeTree);
    for (std::size_t i = 0; i < tables.size(); ++i)
        slot.tables[i] = tables[i].get();
    slot.snapshots = sound.snapshots;
    slot.voicePool = pool;
    slot.soundNumber = soundNumber;
    slot.loadNumber = historyEpoch;
    slot.controls = controls;
    slot.revision = ++revision;
    sessionExchange.publish();
}

void SynthProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    const juce::ScopedLock lock (stateLock);
    if (! newerBytes.isEmpty() && parameterChanges.load() == changesWhenKept)
    {
        destination = newerBytes;                     // untouched since: give it back as it came
        return;
    }
    session::write (currentSessionLocked(), destination);
}

void SynthProcessor::setStateInformation (const void* bytes, int size)
{
    const auto result = session::read (bytes, size);  // all the slow work, without the lock
    std::array<bool, synth::params::count> changed {};
    {
        const juce::ScopedLock lock (stateLock);
        if (result.status == session::Status::rejected)
        {
            setMessageLocked ("Could not load the saved settings: " + result.reason + ". Nothing was changed.");
            return;
        }
        if (result.status == session::Status::newerFormat)
        {
            newerBytes.replaceAll (bytes, static_cast<std::size_t> (size));
            changesWhenKept = parameterChanges.load();
            setMessageLocked ("These settings were saved by a newer version. Nothing was changed. "
                              "They are saved back unchanged until you change a control.");
            return;
        }

        const auto& data = result.data;
        setSoundDataLocked (data.sound);                  // slow: done before the audio side waits
        loadSequence.fetch_add (1, std::memory_order_acq_rel);       // odd: writing
        storeRoutes (routeTree, data.routes);
        pool = data.voicePool;
        offline4x = data.offlineFourTimes;
        scale = data.screenScale;
        // The project's own controller mappings replace what was there.
        controls = data.controls;
        learnWanted = -1;
        learnArmed.store (-1, std::memory_order_release);
        report.clear();
        ++historyEpoch;
        publishSessionLocked();
        for (std::size_t i = 0; i < parameters.size(); ++i)
            changed[i] = parameters[i]->setPlainQuietly (data.values[i]);
        loadSequence.fetch_add (1, std::memory_order_release);       // even: complete

        newerBytes.reset();
        setMessageLocked (result.skippedMappings == 0
                              ? juce::String()
                              : "Loaded the project. " + juce::String (result.skippedMappings)
                                    + (result.skippedMappings == 1 ? " controller mapping" : " controller mappings")
                                    + " could not be used and " + (result.skippedMappings == 1 ? "was" : "were") + " skipped.");

        // A loaded project starts a new history and brings its own preset name.
        history.clear();
        mark = ui::PresetMark {};
        if (data.hasPresetFields)
        {
            mark.name = data.presetName;
            mark.hasReference = ! data.presetModified;
            if (mark.hasReference)
            {
                mark.values = data.values;
                mark.routes = data.routes;
                mark.sound = data.sound;
            }
        }
    }
    // Told after the lock is released, so a host that calls back cannot deadlock it.
    for (std::size_t i = 0; i < parameters.size(); ++i)
        if (changed[i])
            parameters[i]->notifyListeners();
}

int SynthProcessor::voicePool() const
{
    const juce::ScopedLock lock (stateLock);
    return pool;
}

void SynthProcessor::setVoicePool (int voices)
{
    {
        const juce::ScopedLock lock (stateLock);
        if ((voices != 8 && voices != 16 && voices != 32) || voices == pool)
            return;
        pool = voices;
        newerBytes.reset();
        publishSessionLocked();
    }
    markProjectChanged();
}

bool SynthProcessor::offlineFourTimes() const
{
    const juce::ScopedLock lock (stateLock);
    return offline4x;
}

void SynthProcessor::setOfflineFourTimes (bool shouldUse4x)
{
    {
        const juce::ScopedLock lock (stateLock);
        if (offline4x == shouldUse4x)
            return;
        offline4x = shouldUse4x;
        newerBytes.reset();
    }
    markProjectChanged();
}

double SynthProcessor::screenScale() const
{
    const juce::ScopedLock lock (stateLock);
    return scale;
}

void SynthProcessor::setScreenScale (double newScale)
{
    const juce::ScopedLock lock (stateLock);
    if (std::isfinite (newScale))
        scale = juce::jlimit (0.75, 2.0, newScale);
}

int SynthProcessor::routeCount() const
{
    const juce::ScopedLock lock (stateLock);
    return routeTree.getNumChildren();
}

juce::String SynthProcessor::loadMessage() const
{
    const juce::ScopedLock lock (stateLock);
    return message;
}

int SynthProcessor::messageNumber() const
{
    const juce::ScopedLock lock (stateLock);
    return messageCount;
}

void SynthProcessor::setMessageLocked (const juce::String& text)
{
    message = text;
    ++messageCount;
}

void SynthProcessor::setMessage (const juce::String& text)
{
    const juce::ScopedLock lock (stateLock);
    setMessageLocked (text);
}

// ---------------------------------------------------------------- Writing the sound

std::vector<int> SynthProcessor::writeSoundLocked (const Values& values, const synth::RouteTable* routes, bool soundSwitch,
                                                   const synth::SoundData* nextSound)
{
    std::vector<int> changed;
    changed.reserve (values.size());                      // nothing allocates while odd
    if (nextSound != nullptr)
        setSoundDataLocked (*nextSound);
    loadSequence.fetch_add (1, std::memory_order_acq_rel);       // odd: writing
    if (routes != nullptr)
        storeRoutes (routeTree, *routes);
    if (soundSwitch)
        ++soundNumber;
    publishSessionLocked();
    for (const auto& [index, value] : values)
        if (parameters[static_cast<std::size_t> (index)]->setPlainQuietly (value))
            changed.push_back (index);
    loadSequence.fetch_add (1, std::memory_order_release);       // even: complete
    newerBytes.reset();
    return changed;
}

void SynthProcessor::announce (const std::vector<int>& changed, bool touch)
{
    for (const int index : changed)
    {
        auto& p = *parameters[static_cast<std::size_t> (index)];
        if (touch) p.beginChangeGesture();
        p.notifyListeners();
        if (touch) p.endChangeGesture();
    }
}

// A new table for each wave that changed. The old one may still be playing: it waits.
void SynthProcessor::setSoundDataLocked (const synth::SoundData& next)
{
    releaseRetiredWavesLocked();
    for (std::size_t i = 0; i < tables.size(); ++i)
    {
        if (synth::SoundData::sameWave (sound.waves[i], next.waves[i]))
            continue;
        std::shared_ptr<const synth::WaveTable> built;
        if (next.waves[i] != nullptr)
            built = synth::WaveTable::build (*next.waves[i]);
        if (built == nullptr)
            built = sineTable;
        if (tables[i] != sineTable)
            retired.push_back ({ tables[i], revision + 1, -1 });     // gone from the next publish on
        tables[i] = std::move (built);
    }
    sound = next;
}

// A retired table is freed once the audio side plays a session without it and has then
// rendered another tenth of a second, which covers every crossfade.
void SynthProcessor::releaseRetiredWavesLocked()
{
    const unsigned inUse = revisionInUse.load (std::memory_order_acquire);
    const auto now = samplesRendered.load (std::memory_order_acquire);
    const auto wait = static_cast<std::int64_t> (0.1 * std::max (rate.load(), 44100.0));
    std::vector<Retired> waiting;
    for (auto& r : retired)
    {
        if (r.revision <= inUse && r.acknowledgedAt < 0)
            r.acknowledgedAt = now;
        if (r.acknowledgedAt < 0 || now - r.acknowledgedAt < wait)
            waiting.push_back (std::move (r));
    }
    retired = std::move (waiting);
}

void SynthProcessor::releaseRetiredWaves()
{
    const juce::ScopedLock lock (stateLock);
    releaseRetiredWavesLocked();
}

int SynthProcessor::retiredWaveCount() const
{
    const juce::ScopedLock lock (stateLock);
    return static_cast<int> (retired.size());
}

// For changes the host cannot see from parameters: it should offer to save the project.
void SynthProcessor::markProjectChanged()
{
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

// ---------------------------------------------------------------- Screen edits

void SynthProcessor::beginEdit (int index)
{
    if (index < 0 || index >= synth::params::count)
        return;
    auto& p = parameter (index);
    {
        const juce::ScopedLock lock (stateLock);
        for (const auto& e : edits)
            if (e.index == index)
                return;
        edits.push_back ({ index, p.plainValue(), historyEpoch });
    }
    p.beginChangeGesture();
}

void SynthProcessor::continueEdit (int index, float position)
{
    if (index >= 0 && index < synth::params::count)
        parameter (index).setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, position));
}

void SynthProcessor::endEdit (int index)
{
    if (index < 0 || index >= synth::params::count)
        return;
    auto& p = parameter (index);
    bool found = false;
    {
        const juce::ScopedLock lock (stateLock);
        for (auto it = edits.begin(); it != edits.end(); ++it)
            if (it->index == index)
            {
                found = true;
                if (it->epoch == historyEpoch && it->before != p.plainValue())
                {
                    ui::Step step;
                    step.name = p.details().name;
                    step.parameters.push_back ({ index, it->before, p.plainValue() });
                    history.push (std::move (step));
                }
                edits.erase (it);
                break;
            }
    }
    if (found)
        p.endChangeGesture();
}

void SynthProcessor::editParameter (int index, float position, bool mergeable, double seconds)
{
    if (index < 0 || index >= synth::params::count || ! std::isfinite (position))
        return;
    auto& p = parameter (index);
    const float before = p.plainValue();
    unsigned epoch = 0;
    {
        const juce::ScopedLock lock (stateLock);
        epoch = historyEpoch;
    }
    p.beginChangeGesture();
    p.setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, position));
    p.endChangeGesture();

    const juce::ScopedLock lock (stateLock);
    if (epoch != historyEpoch)
        return;
    const ui::ParameterChange change { index, before, p.plainValue() };
    if (mergeable)
        history.pushMergeable (p.details().name, change, seconds);
    else if (change.before != change.after)
    {
        ui::Step step;
        step.name = p.details().name;
        step.parameters.push_back (change);
        history.push (std::move (step));
    }
}

// ---------------------------------------------------------------- F22: pad and wheels

namespace
{
    int padIndex (int axis)
    {
        static const std::array<int, 2> indices { synth::params::indexOf ("global_xy_x"),
                                                  synth::params::indexOf ("global_xy_y") };
        return indices[static_cast<std::size_t> (axis)];
    }
}

void SynthProcessor::beginPadDrag()
{
    beginEdit (padIndex (0));
    beginEdit (padIndex (1));
}

void SynthProcessor::continuePadDrag (float positionX, float positionY)
{
    if (std::isfinite (positionX))
        continueEdit (padIndex (0), positionX);
    if (std::isfinite (positionY))
        continueEdit (padIndex (1), positionY);
}

void SynthProcessor::endPadDrag (const juce::String& stepName)
{
    std::vector<int> ended;
    {
        const juce::ScopedLock lock (stateLock);
        ui::Step step;
        step.name = stepName.toStdString();
        for (int axis = 0; axis < 2; ++axis)
        {
            const int index = padIndex (axis);
            for (auto it = edits.begin(); it != edits.end(); ++it)
                if (it->index == index)
                {
                    const float now = parameter (index).plainValue();
                    if (it->epoch == historyEpoch && it->before != now)
                        step.parameters.push_back ({ index, it->before, now });
                    edits.erase (it);
                    ended.push_back (index);
                    break;
                }
        }
        history.push (std::move (step));                  // nothing moved: no step
    }
    for (const int index : ended)
        parameter (index).endChangeGesture();
}

void SynthProcessor::setPitchWheel (float value) noexcept
{
    const double v = std::isfinite (value) ? juce::jlimit (-1.0, 1.0, static_cast<double> (value)) : 0.0;
    screenPitch.store (8192 + juce::roundToInt (v * (v < 0.0 ? 8192.0 : 8191.0)), std::memory_order_release);
}

void SynthProcessor::setModWheel (float value) noexcept
{
    const double v = std::isfinite (value) ? juce::jlimit (0.0, 1.0, static_cast<double> (value)) : 0.0;
    screenMod.store (juce::roundToInt (v * 127.0), std::memory_order_release);
}

// ---------------------------------------------------------------- F22: CC learn

// The IR loader sleeps up to a second while the IR engine is not in use; a change of the
// reverb's on switch, engine or IR number wakes it at once (crashreport B9).
void SynthProcessor::wakeImpulseLoader()
{
    if (impulseLoader == nullptr)
        return;
    const auto plain = [this] (int index) { return parameters[static_cast<std::size_t> (index)]->plainValue(); };
    const float setting = (plain (reverbOnControl) > 0.5f ? 1.0f : 0.0f) + (plain (reverbEngineControl) > 0.5f ? 2.0f : 0.0f)
                          + 4.0f * plain (reverbImpulseControl);
    if (setting != lastImpulseSetting)
    {
        lastImpulseSetting = setting;
        impulseLoader->wake();
    }
}

void SynthProcessor::ensureTimer()
{
    if (! isTimerRunning() && juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz (30);
}

// Only the mappings changed. The audio side takes them with its next block.
void SynthProcessor::publishControlsLocked()
{
    newerBytes.reset();
    publishSessionLocked();
}

void SynthProcessor::startLearn (int parameterIndex)
{
    if (parameterIndex < 0 || parameterIndex >= synth::params::count)
        return;
    {
        const juce::ScopedLock lock (stateLock);
        learnArmed.store (-1, std::memory_order_release);
        learnCaptured.store (-1, std::memory_order_release);
        learnWanted = parameterIndex;
        report.clear();
        learnArmed.store (parameterIndex, std::memory_order_release);
    }
    ensureTimer();
}

void SynthProcessor::cancelLearn()
{
    const juce::ScopedLock lock (stateLock);
    learnWanted = -1;
    learnArmed.store (-1, std::memory_order_release);
    learnCaptured.store (-1, std::memory_order_release);
}

int SynthProcessor::learnTarget() const
{
    const juce::ScopedLock lock (stateLock);
    return learnWanted;
}

synth::controllers::Table SynthProcessor::controllerMappings() const
{
    const juce::ScopedLock lock (stateLock);
    return controls;
}

juce::String SynthProcessor::controllerReport() const
{
    const juce::ScopedLock lock (stateLock);
    return report;
}

synth::controllers::AddResult SynthProcessor::addMapping (const synth::controllers::Mapping& mapping)
{
    using synth::controllers::AddOutcome;
    synth::controllers::AddResult result;
    {
        const juce::ScopedLock lock (stateLock);
        result = controls.add (mapping);
        const auto name = [this] (int index) { return juce::String (table[static_cast<std::size_t> (index)].name); };
        const auto source = [] (int cc, int channel)
        {
            return "CC " + juce::String (cc) + " on channel " + juce::String (channel);
        };
        if (result.outcome == AddOutcome::full)
            report = "All " + juce::String (synth::controllers::maximumMappings) + " mappings are in use. Remove one first.";
        else if (result.outcome == AddOutcome::unchanged)
            report = source (mapping.controller, mapping.channel) + " already moves " + name (mapping.parameter) + ".";
        else if (result.outcome == AddOutcome::added)
        {
            report = source (mapping.controller, mapping.channel) + " now moves " + name (mapping.parameter) + ".";
            if (result.controlThatLostItsController >= 0)
                report << " It no longer moves " << name (result.controlThatLostItsController) << ".";
            if (result.oldController >= 0)
                report << " " << name (mapping.parameter) << " no longer follows "
                       << source (result.oldController, result.oldChannel) << ".";
            publishControlsLocked();
        }
        else
            report = "That controller cannot be used.";
    }
    if (result.outcome == AddOutcome::added)
    {
        markProjectChanged();
        ensureTimer();
    }
    return result;
}

bool SynthProcessor::removeMapping (int parameterIndex)
{
    {
        const juce::ScopedLock lock (stateLock);
        const int at = controls.indexOfParameter (parameterIndex);
        if (at < 0)
            return false;
        controls.removeAt (at);
        report = "Removed the mapping for " + juce::String (table[static_cast<std::size_t> (parameterIndex)].name) + ".";
        publishControlsLocked();
    }
    markProjectChanged();
    return true;
}

void SynthProcessor::clearMappings()
{
    {
        const juce::ScopedLock lock (stateLock);
        if (controls.count == 0)
            return;
        controls = {};
        report = "Removed every controller mapping.";
        publishControlsLocked();
    }
    markProjectChanged();
}

void SynthProcessor::deliverControllerChanges()
{
    const int captured = learnCaptured.exchange (-1, std::memory_order_acq_rel);
    if (captured >= 0)
    {
        const synth::controllers::Mapping mapping { ((captured >> 7) & 15) + 1, captured & 127, captured >> 11 };
        bool wanted = false;
        {
            const juce::ScopedLock lock (stateLock);
            wanted = learnWanted == mapping.parameter;
            if (wanted)
                learnWanted = -1;
        }
        if (wanted)
            addMapping (mapping);
    }
    // Controls a controller has moved: tell the host their newest values.
    for (std::size_t word = 0; word < movedByController.size(); ++word)
    {
        auto bits = movedByController[word].exchange (0u, std::memory_order_acq_rel);
        for (std::size_t bit = 0; bits != 0u; ++bit, bits >>= 1)
            if ((bits & 1u) != 0u)
                parameters[word * 32 + bit]->notifyListeners();
    }
}

// ---------------------------------------------------------------- Routes

int SynthProcessor::routeDepthParameter (int slot, int layer)
{
    static const std::array<int, synth::numLayers> first {
        synth::params::indexOf ("l1_route01_depth"), synth::params::indexOf ("l2_route01_depth"),
        synth::params::indexOf ("l3_route01_depth") };
    return first[static_cast<std::size_t> (juce::jlimit (0, synth::numLayers - 1, layer))] + slot;
}

namespace
{
    bool isLayer (int layer)    { return layer >= 0 && layer < synth::numLayers; }
}

synth::RouteIdentity SynthProcessor::route (int slot, int layer) const
{
    if (slot < 0 || slot >= synth::numRoutes || ! isLayer (layer))
        return {};
    const juce::ScopedLock lock (stateLock);
    return readRoutes (routeTree)[static_cast<std::size_t> (layer)][static_cast<std::size_t> (slot)];
}

synth::RouteTable SynthProcessor::routeTable() const
{
    const juce::ScopedLock lock (stateLock);
    return readRoutes (routeTree);
}

int SynthProcessor::lowestFreeRouteSlot (int layer) const
{
    if (! isLayer (layer))
        return -1;
    const juce::ScopedLock lock (stateLock);
    const auto routes = readRoutes (routeTree);
    for (int slot = 0; slot < synth::numRoutes; ++slot)
        if (! routes[static_cast<std::size_t> (layer)][static_cast<std::size_t> (slot)].isUsed())
            return slot;
    return -1;
}

namespace
{
    bool isValidRoute (const synth::RouteIdentity& r)
    {
        const auto within = [] (int v, int count) { return v >= 0 && v < count; };
        return r.isUsed() && within (static_cast<int> (r.source), synth::numModSources)
               && within (static_cast<int> (r.dest), synth::numModDests)
               && within (static_cast<int> (r.via), synth::numModSources);
    }
}

bool SynthProcessor::addRoute (int slot, synth::RouteIdentity next, int layer, float depthPercent)
{
    if (! isValidRoute (next) || ! isLayer (layer) || route (slot, layer).isUsed() || ! std::isfinite (depthPercent))
        return false;
    return applyRoute (slot, layer, next, true, depthPercent, "Add ");
}

bool SynthProcessor::changeRoute (int slot, synth::RouteIdentity next, int layer)
{
    const auto now = route (slot, layer);
    if (! isValidRoute (next) || ! now.isUsed() || now == next)
        return false;
    return applyRoute (slot, layer, next, false, 0.0f, "Change ");
}

bool SynthProcessor::removeRoute (int slot, int layer)
{
    if (! route (slot, layer).isUsed())
        return false;
    return applyRoute (slot, layer, {}, true, 0.0f, "Remove ");
}

bool SynthProcessor::applyRoute (int slot, int layer, synth::RouteIdentity next, bool setDepth, float depthPercent,
                                 const char* verb)
{
    if (slot < 0 || slot >= synth::numRoutes || ! isLayer (layer))
        return false;
    std::vector<int> changed;
    {
        const juce::ScopedLock lock (stateLock);
        auto routes = readRoutes (routeTree);
        auto& at = routes[static_cast<std::size_t> (layer)][static_cast<std::size_t> (slot)];
        ui::Step step;
        step.name = (verb + (layer == 0 ? juce::String ("route ") : "layer " + juce::String (layer + 1) + " route ")
                     + juce::String (slot + 1)).toStdString();
        step.routes.push_back ({ layer, slot, at, next });
        at = next;
        Values values;
        if (setDepth)
        {
            const int depth = routeDepthParameter (slot, layer);
            const float before = parameter (depth).plainValue();
            const float after = synth::params::limit (table[static_cast<std::size_t> (depth)], depthPercent);
            if (before != after)
            {
                step.parameters.push_back ({ depth, before, after });
                values.emplace_back (depth, after);
            }
        }
        changed = writeSoundLocked (values, &routes, false);
        history.push (std::move (step));
    }
    announce (changed, true);
    markProjectChanged();
    return true;
}

// ---------------------------------------------------------------- Waves and snapshots

std::shared_ptr<const synth::WaveData> SynthProcessor::wave (int layer, int oscillator) const
{
    if (! isLayer (layer) || oscillator < 0 || oscillator >= synth::numOscillators)
        return {};
    const juce::ScopedLock lock (stateLock);
    return sound.waves[static_cast<std::size_t> (synth::waveSlot (layer, oscillator))];
}

synth::SoundData SynthProcessor::soundData() const
{
    const juce::ScopedLock lock (stateLock);
    return sound;
}

bool SynthProcessor::setWave (int layer, int oscillator, std::shared_ptr<const synth::WaveData> next, int typeToSet,
                              const juce::String& stepName)
{
    if (! isLayer (layer) || oscillator < 0 || oscillator >= synth::numOscillators
        || (next != nullptr && ! next->isValid()) || typeToSet > 2)
        return false;
    const int type = synth::params::indexOf ("l" + std::to_string (layer + 1) + "_osc" + std::to_string (oscillator + 1)
                                             + "_type");
    std::vector<int> changed;
    {
        const juce::ScopedLock lock (stateLock);
        const auto slot = static_cast<std::size_t> (synth::waveSlot (layer, oscillator));
        ui::Step step;
        step.name = stepName.toStdString();
        synth::SoundData after = sound;
        if (! synth::SoundData::sameWave (sound.waves[slot], next))
        {
            step.waves.push_back ({ static_cast<int> (slot), sound.waves[slot], next });
            after.waves[slot] = std::move (next);
        }
        Values values;
        if (typeToSet >= 0)
        {
            const float before = parameter (type).plainValue();
            if (before != static_cast<float> (typeToSet))
            {
                step.parameters.push_back ({ type, before, static_cast<float> (typeToSet) });
                values.emplace_back (type, static_cast<float> (typeToSet));
            }
        }
        if (step.isEmpty())
            return false;
        changed = writeSoundLocked (values, nullptr, false, &after);
        history.push (std::move (step));
    }
    announce (changed, true);
    markProjectChanged();
    return true;
}

bool SynthProcessor::importWavetable (int layer, int oscillator, const juce::File& file)
{
    juce::MemoryBlock bytes;
    juce::String problem = presets::readWholeFile (file, static_cast<int> (synth::maximumWavBytes), bytes);
    auto data = std::make_shared<synth::WaveData>();
    if (problem.isEmpty())
        problem = juce::String (synth::readWavetableWav (bytes.getData(), bytes.getSize(), *data));
    if (problem.isNotEmpty())
    {
        setMessage ("Could not import \"" + file.getFileName() + "\": " + problem + ". Nothing was changed.");
        return false;
    }
    const int frames = data->frames();
    if (! setWave (layer, oscillator, std::move (data), frames > 1 ? 2 : 1, "Import wave"))
    {
        setMessage ("\"" + file.getFileName() + "\" is already loaded there. Nothing was changed.");
        return false;
    }
    setMessage ("Imported \"" + file.getFileName() + "\": " + juce::String (frames)
                + (frames == 1 ? " frame" : " frames") + " into layer " + juce::String (layer + 1) + ", oscillator "
                + juce::String (oscillator + 1) + ".");
    return true;
}

bool SynthProcessor::captureSnapshot (int index)
{
    if (index < 0 || index >= synth::numSnapshots)
        return false;
    synth::AudioSession session;
    {
        const juce::ScopedLock lock (stateLock);
        session.routes = readRoutes (routeTree);
    }
    auto patch = std::make_unique<synth::Patch>();
    synth::buildPatch (*patch, table, currentValues(), session);
    synth::Snapshot next;
    next.capture (patch->layer);
    return setSnapshot (index, next, "Capture snapshot " + juce::String (index + 1));
}

bool SynthProcessor::clearSnapshot (int index)
{
    return index >= 0 && index < synth::numSnapshots
           && setSnapshot (index, {}, "Clear snapshot " + juce::String (index + 1));
}

bool SynthProcessor::setSnapshot (int index, const synth::Snapshot& next, const juce::String& stepName)
{
    {
        const juce::ScopedLock lock (stateLock);
        const auto i = static_cast<std::size_t> (index);
        if (synth::SoundData::sameSnapshot (sound.snapshots[i], next))
            return false;
        ui::Step step;
        step.name = stepName.toStdString();
        step.snapshots.push_back ({ index, sound.snapshots[i], next });
        synth::SoundData after = sound;
        after.snapshots[i] = next;
        writeSoundLocked ({}, nullptr, false, &after);
        history.push (std::move (step));
    }
    markProjectChanged();
    return true;
}

bool SynthProcessor::snapshotCaptured (int index) const
{
    if (index < 0 || index >= synth::numSnapshots)
        return false;
    const juce::ScopedLock lock (stateLock);
    return sound.snapshots[static_cast<std::size_t> (index)].captured;
}

void SynthProcessor::setDisplayState (bool visible, int layer) noexcept
{
    displayLayer.store (juce::jlimit (0, synth::numLayers - 1, layer), std::memory_order_relaxed);
    displayWanted.store (visible, std::memory_order_release);
}

bool SynthProcessor::readDisplay (synth::DisplaySnapshot& out) noexcept
{
    if (! displayExchange.update())
        return false;
    out = displayExchange.readSlot();
    return true;
}

// ---------------------------------------------------------------- Presets

juce::File SynthProcessor::presetFolder() const
{
    const juce::ScopedLock lock (stateLock);
    return folder;
}

void SynthProcessor::setPresetFolder (const juce::File& next)
{
    const juce::ScopedLock lock (stateLock);
    folder = next;
}

juce::String SynthProcessor::presetName() const
{
    const juce::ScopedLock lock (stateLock);
    return juce::String::fromUTF8 (mark.name.c_str());
}

juce::File SynthProcessor::presetFile() const
{
    const juce::ScopedLock lock (stateLock);
    const auto from = juce::String::fromUTF8 (mark.file.c_str());
    return juce::File::isAbsolutePath (from) ? juce::File (from) : juce::File();
}

bool SynthProcessor::modifiedLocked() const
{
    if (! mark.hasReference)
        return true;
    if (readRoutes (routeTree) != mark.routes || sound != mark.sound)
        return true;
    for (std::size_t i = 0; i < parameters.size(); ++i)
        if (synth::params::isInPreset (table[i])
            && std::abs (synth::params::toNormalised (table[i], parameters[i]->plainValue())
                         - synth::params::toNormalised (table[i], mark.values[i])) > 1.0e-6f)
            return true;
    return false;
}

bool SynthProcessor::presetModified() const
{
    const juce::ScopedLock lock (stateLock);
    return modifiedLocked();
}

// A preset load or Init: one sound switch and one undo step.
void SynthProcessor::applyPresetSound (const synth::ParameterValues& next, const synth::RouteTable& routes,
                                       const synth::SoundData& nextSound, const juce::String& name,
                                       const juce::String& stepName, const juce::String& from, bool savedAsIs)
{
    std::vector<int> changed;
    {
        const juce::ScopedLock lock (stateLock);
        ui::Step step;
        step.name = stepName.toStdString();
        step.soundSwitch = true;
        Values values;
        for (std::size_t i = 0; i < parameters.size(); ++i)
        {
            if (! synth::params::isInPreset (table[i]))
                continue;
            const float before = parameters[i]->plainValue();
            const float after = synth::params::limit (table[i], next[i]);
            if (before != after)
            {
                step.parameters.push_back ({ static_cast<int> (i), before, after });
                values.emplace_back (static_cast<int> (i), after);
            }
        }
        const auto was = readRoutes (routeTree);
        for (int l = 0; l < synth::numLayers; ++l)
            for (int r = 0; r < synth::numRoutes; ++r)
            {
                const auto li = static_cast<std::size_t> (l);
                const auto ri = static_cast<std::size_t> (r);
                if (! (was[li][ri] == routes[li][ri]))
                    step.routes.push_back ({ l, r, was[li][ri], routes[li][ri] });
            }
        for (int w = 0; w < synth::numWaveSlots; ++w)
        {
            const auto i = static_cast<std::size_t> (w);
            if (! synth::SoundData::sameWave (sound.waves[i], nextSound.waves[i]))
                step.waves.push_back ({ w, sound.waves[i], nextSound.waves[i] });
        }
        for (int n = 0; n < synth::numSnapshots; ++n)
        {
            const auto i = static_cast<std::size_t> (n);
            if (! synth::SoundData::sameSnapshot (sound.snapshots[i], nextSound.snapshots[i]))
                step.snapshots.push_back ({ n, sound.snapshots[i], nextSound.snapshots[i] });
        }
        step.markBefore = mark;
        step.markAfter.name = name.toStdString();
        step.markAfter.file = from.toStdString();
        if (savedAsIs)
        {
            step.markAfter.values = next;
            step.markAfter.routes = routes;
            step.markAfter.sound = nextSound;
        }
        else
            step.markAfter.hasReference = false;           // shows as modified until saved
        step.markChanged = step.markBefore != step.markAfter;
        changed = writeSoundLocked (values, &routes, true, &nextSound);
        mark = step.markAfter;
        history.push (std::move (step));
    }
    announce (changed, false);
    markProjectChanged();
}

bool SynthProcessor::finishPresetLoad (presets::ReadResult result, const juce::String& name, const juce::File& file)
{
    if (result.status != presets::Status::loaded)
    {
        setMessage ("Could not load \"" + name + "\": " + result.reason + ". Nothing was changed.");
        return false;
    }
    if (result.m1pSynth > 0)
    {
        // Converted, not saved in this synth's format yet: it shows as changed.
        applyPresetSound (result.values, result.routes, result.sound, name, "Import " + name, file.getFullPathName(), false);
        const juce::String summary = "Imported synth " + juce::String (result.m1pSynth) + ": "
            + juce::String (result.importedCount) + " from the format report, "
            + juce::String (result.guessedCount) + " guessed, "
            + juce::String (result.limitedCount) + " limited, "
            + juce::String (result.notImportedCount) + " notes on what was not imported. "
            + "Not checked by ear or against the hardware.";
        const juce::ScopedLock lock (stateLock);
        lastM1pSynth = result.m1pSynth;
        lastImport = std::move (result.report);
        lastImportSummary = summary;
        setMessageLocked (summary);
        return true;
    }
    applyPresetSound (result.values, result.routes, result.sound, name, "Load " + name, file.getFullPathName());
    setMessage (result.repaired == 0
                    ? juce::String()
                    : "Loaded \"" + name + "\". " + juce::String (result.repaired)
                          + (result.repaired == 1 ? " setting or route could not be used as written and was"
                                                  : " settings or routes could not be used as written and were")
                          + " replaced, limited or skipped.");
    return true;
}

bool SynthProcessor::loadPreset (const juce::String& listedName, int m1pSynth)
{
    const auto listing = presets::list (presetFolder(), false);
    const int at = presets::find (listing, listedName);
    if (at < 0)
    {
        setMessage ("Could not load \"" + listedName + "\": "
                    + (listing.problem.isNotEmpty() ? listing.problem : juce::String ("the file is missing."))
                    + " Nothing was changed.");
        return false;
    }
    return loadPresetFile (listing.files[at], m1pSynth);
}

bool SynthProcessor::loadPresetFile (const juce::File& file, int m1pSynth)
{
    if (m1pSynth < 1 || m1pSynth > 3)
    {
        const juce::ScopedLock lock (stateLock);
        m1pSynth = lastM1pSynth;
    }
    return finishPresetLoad (presets::readFile (file, m1pSynth), nameFromFile (file), file);
}

bool SynthProcessor::loadFactory (const juce::String& id)
{
    const synth::factory::Recipe* recipe = nullptr;
    for (const auto& r : synth::factory::sounds())
        if (id == r.id)
            recipe = &r;
    if (recipe == nullptr)
    {
        setMessage ("Could not load the factory sound: there is none with that id. Nothing was changed.");
        return false;
    }
    const auto built = synth::factory::build (*recipe);
    const juce::String name (recipe->name);
    applyPresetSound (built.values, built.routes, {}, name, "Load " + name, library::factoryKey (id));
    setMessage ({});
    return true;
}

bool SynthProcessor::loadStarter (synth::factory::Kind kind)
{
    const auto at = static_cast<std::size_t> (kind);
    if (at >= synth::factory::starters().size())
        return false;
    const auto& recipe = synth::factory::starters()[at];
    const auto built = synth::factory::build (recipe);
    const juce::String name (recipe.name);
    applyPresetSound (built.values, built.routes, {}, name, name);
    setMessage ({});
    return true;
}

// ---------------------------------------------------------------- Phase 25: randomizer

double SynthProcessor::randomizeAmount() const                { return randomAmount.load(); }
void SynthProcessor::setRandomizeAmount (double amount)       { randomAmount.store (ui::limitRandomAmount (amount)); }

bool SynthProcessor::randomizeSound()
{
    return randomizeSound (static_cast<std::uint32_t> (juce::Random::getSystemRandom().nextInt()));
}

bool SynthProcessor::randomizeSound (std::uint32_t seed)
{
    const double amount = randomizeAmount();
    std::vector<int> changed;
    {
        const juce::ScopedLock lock (stateLock);
        if (! edits.empty())
            return false;                                  // not in the middle of a drag
        const auto next = ui::randomize (currentValues(), readRoutes (routeTree), amount, seed);
        ui::Step step;
        step.name = "Randomize";
        Values values;
        values.reserve (next.size());
        for (const auto& [index, after] : next)
        {
            step.parameters.push_back ({ index, parameter (index).plainValue(), after });
            values.emplace_back (index, after);
        }
        if (values.empty())
        {
            setMessageLocked ("Randomize found nothing to turn. Nothing was changed.");
            return false;
        }
        // All the new values reach the audio side together, and are exactly these.
        changed = writeSoundLocked (values, nullptr, false, nullptr);
        history.push (std::move (step));
        setMessageLocked ({});
    }
    announce (changed, true);                              // one host gesture for each
    markProjectChanged();
    return true;
}

juce::String SynthProcessor::presetFactoryId() const
{
    const juce::ScopedLock lock (stateLock);
    const auto from = juce::String::fromUTF8 (mark.file.c_str());
    return from.startsWith ("factory:") ? from.fromFirstOccurrenceOf (":", false, false) : juce::String();
}

void SynthProcessor::initPatch()
{
    applyPresetSound (synth::defaultValues(), {}, {}, {}, "Init");
    setMessage ({});
}

juce::String SynthProcessor::nameFromFile (const juce::File& file)
{
    const auto name = file.getFileNameWithoutExtension().toStdString();
    if (! ui::presetNameProblem (name).empty())
        return "Imported preset";                          // the file's name is not allowed here
    return juce::String::fromUTF8 (ui::trimmedName (name).c_str());
}

bool SynthProcessor::importM1p (const juce::File& file, int synthNumber)
{
    // Read as .m1p whatever the name ends in: the person chose it as one.
    juce::MemoryBlock bytes;
    auto problem = presets::readWholeFile (file, static_cast<int> (synth::m1p::maximumBytes), bytes);
    presets::ReadResult result;
    if (problem.isEmpty())
        result = presets::readM1pBytes (bytes.getData(), bytes.getSize(), synthNumber);
    else
        result.reason = problem;
    return finishPresetLoad (std::move (result), nameFromFile (file), file);
}

std::vector<synth::m1p::Entry> SynthProcessor::importReport() const
{
    const juce::ScopedLock lock (stateLock);
    return lastImport;
}

juce::String SynthProcessor::importSummary() const
{
    const juce::ScopedLock lock (stateLock);
    return lastImportSummary;
}

bool SynthProcessor::stepPreset (int direction)
{
    // While a factory sound is loaded, Previous and Next stay among the factory sounds.
    const auto factoryId = presetFactoryId();
    if (factoryId.isNotEmpty())
    {
        const auto ids = library::factoryOrder();
        const int at = ids.indexOf (factoryId);
        if (at >= 0)
            return loadFactory (ids[(at + (direction < 0 ? ids.size() - 1 : 1)) % ids.size()]);
    }
    const auto listing = presets::list (presetFolder());
    const int n = listing.names.size();
    int at = presets::neighbour (listing, presetName(), direction, presetFile());
    if (at < 0)
    {
        setMessage (listing.problem.isNotEmpty() ? listing.problem
                                                 : juce::String ("There are no presets in the preset folder yet."));
        return false;
    }
    int synthNumber = 1;
    {
        const juce::ScopedLock lock (stateLock);
        synthNumber = lastM1pSynth;
    }
    int skipped = 0;
    for (int tried = 0; tried < n; ++tried)
    {
        const auto file = listing.files[at];
        int used = synthNumber;
        auto result = presets::readFile (file, used);
        // A .m1p file may hold nothing for the synth chosen last: try the others.
        for (int other = 1; other <= 3 && result.status != presets::Status::loaded
                            && presets::kindOf (file) == presets::Kind::m1p; ++other)
            if (other != synthNumber)
            {
                auto again = presets::readFile (file, other);
                if (again.status == presets::Status::loaded)
                {
                    result = std::move (again);
                    used = other;
                }
            }
        if (result.status == presets::Status::loaded)
        {
            const bool converted = result.m1pSynth > 0;
            finishPresetLoad (std::move (result), nameFromFile (file), file);
            if (skipped > 0 || converted)
            {
                juce::String text = "Loaded \"" + listing.names[at] + "\".";
                if (converted)
                    text << " It is a .m1p file: synth " << used
                         << " was converted. Click it on the Library page to choose another synth.";
                if (skipped > 0)
                    text << " Skipped " << skipped << (skipped == 1 ? " file that" : " files that") << " could not be loaded.";
                setMessage (text);
            }
            return true;
        }
        ++skipped;
        at = (at + (direction < 0 ? n - 1 : 1)) % n;
    }
    setMessage ("None of the presets in the folder could be loaded. Nothing was changed.");
    return false;
}

SynthProcessor::SaveOutcome SynthProcessor::savePreset (const juce::String& typed, bool replaceConfirmed,
                                                        const presets::WriteFaults* faults)
{
    const auto problem = ui::presetNameProblem (typed.toStdString());
    if (! problem.empty())
    {
        setMessage ("Not saved. " + juce::String (problem) + ".");
        return SaveOutcome::failed;
    }
    juce::String name = juce::String::fromUTF8 (ui::trimmedName (typed.toStdString()).c_str());
    // A typed ".polypreset" is not doubled.
    if (name.endsWithIgnoreCase (presets::extension) && name.length() > juce::String (presets::extension).length())
        name = name.dropLastCharacters (juce::String (presets::extension).length()).trimEnd();
    const juce::File source = presetFile();
    const juce::File target = presets::fileFor (presetFolder(), name);
    if (target.existsAsFile())
    {
        name = target.getFileNameWithoutExtension();      // keeps the file's own capitals
        if (presets::readFile (target).status == presets::Status::newerFormat)
        {
            setMessage ("Not saved. \"" + name + "\" was made by a newer version and is not replaced. Use another name.");
            return SaveOutcome::failed;
        }
        if (! replaceConfirmed)
            return SaveOutcome::needsConfirmation;
    }

    synth::ParameterValues values {};
    synth::RouteTable routes {};
    synth::SoundData saved;
    {
        const juce::ScopedLock lock (stateLock);
        values = currentValues();
        routes = readRoutes (routeTree);
        saved = sound;
    }
    const auto failure = presets::writeSafely (target, presets::toXmlText (values, routes, saved), faults);
    if (failure.isNotEmpty())
    {
        setMessage ("Not saved: " + failure + ". An existing file was left as it was.");
        return SaveOutcome::failed;
    }
    {
        const juce::ScopedLock lock (stateLock);
        // Say so when what was loaded is not the file that has now been written.
        const bool fromReadOnly = source != juce::File() && presets::kindOf (source) != presets::Kind::native
                                  && juce::String::fromUTF8 (mark.name.c_str()).equalsIgnoreCase (name);
        mark.name = name.toStdString();
        mark.file = target.getFullPathName().toStdString();
        mark.hasReference = true;
        mark.values = values;
        mark.routes = routes;
        mark.sound = saved;
        newerBytes.reset();
        setMessageLocked (fromReadOnly ? "Saved to \"" + target.getFileName() + "\". \"" + source.getFileName()
                                             + "\" was not changed."
                                       : juce::String());
    }
    markProjectChanged();
    return SaveOutcome::saved;
}

// ---------------------------------------------------------------- Undo and redo

bool SynthProcessor::undo()   { return takeStep (false); }
bool SynthProcessor::redo()   { return takeStep (true); }

bool SynthProcessor::takeStep (bool redoing)
{
    std::vector<int> changed;
    bool touch = true;
    {
        const juce::ScopedLock lock (stateLock);
        ui::Step step;
        if (! edits.empty() || ! (redoing ? history.redo (step) : history.undo (step)))
            return false;
        Values values;
        values.reserve (step.parameters.size());
        for (const auto& p : step.parameters)
            values.emplace_back (p.index, redoing ? p.after : p.before);
        auto routes = readRoutes (routeTree);
        for (const auto& r : step.routes)
            routes[static_cast<std::size_t> (r.layer)][static_cast<std::size_t> (r.slot)] = redoing ? r.after : r.before;
        synth::SoundData next = sound;
        for (const auto& w : step.waves)
            next.waves[static_cast<std::size_t> (w.slot)] = redoing ? w.after : w.before;
        for (const auto& n : step.snapshots)
            next.snapshots[static_cast<std::size_t> (n.index)] = redoing ? n.after : n.before;
        const bool soundData = ! step.waves.empty() || ! step.snapshots.empty();
        changed = writeSoundLocked (values, &routes, step.soundSwitch, soundData ? &next : nullptr);
        if (step.markChanged)
            mark = redoing ? step.markAfter : step.markBefore;
        touch = ! step.soundSwitch;
    }
    announce (changed, touch);
    markProjectChanged();
    return true;
}

bool SynthProcessor::canUndo() const
{
    const juce::ScopedLock lock (stateLock);
    return history.canUndo();
}

bool SynthProcessor::canRedo() const
{
    const juce::ScopedLock lock (stateLock);
    return history.canRedo();
}

juce::String SynthProcessor::undoName() const
{
    const juce::ScopedLock lock (stateLock);
    return juce::String::fromUTF8 (history.undoName().c_str());
}

juce::String SynthProcessor::redoName() const
{
    const juce::ScopedLock lock (stateLock);
    return juce::String::fromUTF8 (history.redoName().c_str());
}

juce::AudioProcessorEditor* SynthProcessor::createEditor()
{
    return new SynthEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SynthProcessor();
}
