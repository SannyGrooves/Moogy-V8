#include "synth/SynthEngine.h"

#include <limits>

namespace synth
{
namespace
{
    constexpr int firTail = 80, iirTail = 2048;   // output samples to flush a downsampler
    constexpr double bypassCurveEnd = 3.0;        // same fade shape as a stolen voice
}

void SynthEngine::prepare (double newRate, const Options& options)
{
    prepared = std::isfinite (newRate) && newRate >= minSafeRate && newRate <= maxSafeRate;
    hostRate = prepared ? newRate : 48000.0;
    supported = prepared && newRate >= minSupportedRate && newRate <= maxSupportedRate;
    factor = options.oversampling == 4 ? 4 : 2;
    decimatorType = options.decimator;
    internalRate = hostRate * factor;
    globals.noiseGain = noiseGainFor (internalRate);
    rampSamples = std::max (1, static_cast<int> (std::lround (rampSeconds * internalRate)));
    fadeSamples = std::max (1, static_cast<int> (std::lround (fadeSeconds * internalRate)));

    for (int l = 0; l < numLayers; ++l)
    {
        decimateLeft[static_cast<std::size_t> (l)].prepare (factor, decimatorType);
        decimateRight[static_cast<std::size_t> (l)].prepare (factor, decimatorType);
        voiceFx[static_cast<std::size_t> (l)].prepare (internalRate);
        hostFx[static_cast<std::size_t> (l)].prepare (hostRate);
    }
    reverb.prepare (hostRate);
    timeSource.prepare (hostRate);
    holdRise = std::pow (10.0, 1.0 / hostRate);              // 20 dB each second
    holdFallDb = 20.0 / hostRate;
    const int natural = prepared ? decimateLeft[0].latencySamples() : 0;
    output.prepare (hostRate, prepared ? options.fixedLatencySamples - natural : 0, rampSeconds);
    latency = prepared ? natural + output.latencySamples() : 0;   // + the multiband lookahead
    bypassLength = std::max (1, static_cast<int> (std::lround (fadeSeconds * hostRate)));
    bypassRatio = std::pow (bypassCurveEnd, 1.0 / bypassLength);
    reset();
}

void SynthEngine::reset() noexcept
{
    bypass = Bypass::off;
    bypassRequested = false;
    serial = 0;
    seedCounter = 0;
    stats = {};
    if (exchange.update())          // a patch published but not yet picked up must not be lost
        (switching ? switchTarget : currentPatch) = exchange.readSlot();
    clearSound();
}

// Immediate silence: voices, tails, held keys, pedal and controllers. Keeps the patch.
void SynthEngine::clearSound() noexcept
{
    if (switching)                       // reset or bypass: the new sound wins, queued MIDI goes
    {
        currentPatch = switchTarget;
        switching = false;
    }
    switchWaitsForBypass = false;
    switchQueued = 0;
    switchSamplesLeft = 0;
    for (auto& v : voices)
        v.clear();
    for (int l = 0; l < numLayers; ++l)
    {
        const auto i = static_cast<std::size_t> (l);
        decimateLeft[i].reset();
        decimateRight[i].reset();
        tail[i] = 0;
        lastNote[i] = -1;
        held[i].clear();
        effectQuiet[i] = 0;
        effectLive[i] = false;
    }
    resetPerformer();
    multibandHold.fill (0.0);
    outputPeakHold = 0.0;
    pedalDown = false;
    polyPressure.fill (0.0f);
    modWheel.snap (0.0);
    pitchBend.snap (0.0);
    channelPressure.snap (0.0);
    applyPatch (currentPatch, true);
    for (auto& f : voiceFx) f.reset();
    for (auto& f : hostFx) f.reset();
    reverb.reset();
    output.reset();
    settlePending = false;
}

void SynthEngine::setPatch (const Patch& next) noexcept
{
    incomingPatch = next;
    incomingPatch.sanitise();
    if (switching)
        switchTarget = incomingPatch;
    else
        applyPatch (incomingPatch, activeVoiceCount() + fadingVoiceCount() == 0);
}

void SynthEngine::switchPatch (const Patch& next) noexcept
{
    switchTarget = next;
    switchTarget.sanitise();
    if (switching)
        return;                          // the running fade carries on to the newest sound
    if (bypass == Bypass::fading)
    {
        // The bypass fade is already taking the old sound away. Cutting in would click, so
        // the new sound applies when that fade clears everything (at most 3 ms from now).
        switching = true;
        switchWaitsForBypass = true;
        return;
    }
    bool tails = reverb.isActive() && reverb.hasTail();
    for (const bool live : effectLive)
        tails = tails || live;
    if (! prepared || bypass == Bypass::silent || (activeVoiceCount() + fadingVoiceCount() == 0 && ! tails))
    {
        switching = true;
        finishSwitch();
        return;
    }
    switching = true;
    switchQueued = 0;
    switchSamplesLeft = fadeSamples / factor + 1;
    armSettle();
    fadeAll();
}

// Once a fade of everything has ended, the output multiband lets go of the old sound
// (crashreport B2). A sound switch and CC 120 do the same, at the same sample.
void SynthEngine::armSettle() noexcept
{
    settlePending = true;
    settleSamplesLeft = fadeSamples / factor + 1;
}

void SynthEngine::finishSwitch() noexcept
{
    switching = false;
    switchSamplesLeft = 0;
    for (auto& v : voices)
        if (v.state != Voice::State::free)
            v.clear();                   // already silent, except when the queue filled up
    for (auto& h : held)
        h.clear();
    lastNote.fill (-1);
    resetPerformer();
    for (auto& f : voiceFx) f.reset();
    for (auto& f : hostFx) f.reset();            // the old sound's echoes go with it
    effectLive.fill (false);
    applyPatch (switchTarget, true, false);      // the output level still ramps
    reverb.reset();

    const int queued = switchQueued;
    switchQueued = 0;
    for (int i = 0; i < queued && ! switching; ++i)
    {
        const auto& m = switchQueue[static_cast<std::size_t> (i)];
        handleMidi (m.data.data(), m.size);
    }
}

// True if the message was queued. When the queue is full the switch finishes first, and
// the caller then handles the message normally.
bool SynthEngine::queueDuringSwitch (int status, int data1, int data2) noexcept
{
    if (! switching)
        return false;
    if (switchQueued >= switchQueueSize)
    {
        finishSwitch();
        return false;
    }
    auto& m = switchQueue[static_cast<std::size_t> (switchQueued++)];
    m.data = { static_cast<std::uint8_t> (status), static_cast<std::uint8_t> (data1), static_cast<std::uint8_t> (data2) };
    m.size = static_cast<std::uint8_t> ((status & 0xF0) == 0xD0 || (status & 0xF0) == 0xC0 ? 2 : 3);
    return true;
}

void SynthEngine::setBypassed (bool shouldBeBypassed) noexcept
{
    bypassRequested = shouldBeBypassed;
    if (shouldBeBypassed && bypass == Bypass::off)
    {
        bypass = Bypass::fading;
        bypassLeft = bypassLength;
        bypassCurve = 1.0;
    }
    else if (! shouldBeBypassed && bypass == Bypass::silent)
        bypass = Bypass::off;
    // A fade that has started always finishes, so no old note can survive it.
}

void SynthEngine::publishPatch (const Patch& patch) noexcept
{
    Patch& slot = exchange.writeSlot();
    slot = patch;
    slot.sanitise();
    exchange.publish();
}

void SynthEngine::setTempo (double bpm) noexcept
{
    timeSource.setHostTempo (bpm);
    globals.tempo = timeSource.tempo();
}

void SynthEngine::setHostTransport (bool hasTempo, double bpm, bool playing, bool hasPosition, double quarters) noexcept
{
    timeSource.setHostTransport (hasTempo, bpm, playing, hasPosition, quarters);
    globals.tempo = timeSource.tempo();
}

void SynthEngine::pickUpPatch() noexcept
{
    if (exchange.update())
    {
        if (switching)
            switchTarget = exchange.readSlot();
        else
            applyPatch (exchange.readSlot(), activeVoiceCount() + fadingVoiceCount() == 0);
    }
}

void SynthEngine::applyPatch (const Patch& next, bool immediately) noexcept
{
    applyPatch (next, immediately, immediately);
}

void SynthEngine::applyPatch (const Patch& next, bool immediately, bool snapOutputLevel) noexcept
{
    bool fadeEverything = next.voicePool != pool;
    for (int l = 0; l < numLayers; ++l)
    {
        const auto& was = layers[static_cast<std::size_t> (l)].settings;
        const auto& is = next.layer[static_cast<std::size_t> (l)];
        fadeEverything = fadeEverything || was.mode != is.mode;
    }
    if (fadeEverything && ! immediately)
        fadeAll();

    const SequencerSettings sequencerWas = currentPatch.sequencer;
    pool = next.voicePool;
    const int ramp = immediately ? 0 : rampSamples;
    for (int l = 0; l < numLayers; ++l)
    {
        const auto li = static_cast<std::size_t> (l);
        const auto& is = next.layer[li];
        const auto& was = layers[li].settings;
        if (! is.enabled && ! immediately)
        {
            fadeLayer (l);
            held[li].clear();
        }
        // An arpeggiator that is switched off (or loses its layer) ends its notes and keys.
        if (was.arp.on && (! is.arp.on || ! is.enabled))
            arps[li].reset (*this, 1u << l);
        else if (was.arp.hold && ! is.arp.hold)
            arps[li].dropReleased();
    }
    if (&next != &currentPatch)
        currentPatch = next;
    if (sequencerWas.on && (! currentPatch.sequencer.on || currentPatch.sequencer.mode != sequencerWas.mode))
    {
        stopSequencerNote();
        sequencerKeys.clear();
        steps.restart();
    }
    if (! currentPatch.sequencer.on
        || (snapshotInUse > 0 && ! currentPatch.snapshots[static_cast<std::size_t> (snapshotInUse - 1)].captured))
        snapshotInUse = 0;

    timeSource.setSource (currentPatch.clockSource, currentPatch.internalTempo);
    globals.tempo = timeSource.tempo();
    applyLayers (ramp);
    if (ramp == 0) bendRange.snap (currentPatch.bendRange);
    else bendRange.setTarget (currentPatch.bendRange, ramp);
    if (ramp == 0) padX.snap (currentPatch.padX);
    else padX.setTarget (currentPatch.padX, ramp);
    if (ramp == 0) padY.snap (currentPatch.padY);
    else padY.setTarget (currentPatch.padY, ramp);
    reverb.apply (currentPatch.reverb, immediately);
    output.multiband.setSettings (currentPatch.multiband, immediately);
    output.setLevel (currentPatch.outputLevelDb, snapOutputLevel);
}

// The layers as they should sound now: the patch, with the sequencer's snapshot if one
// is in use. `samples` 0 applies at once.
void SynthEngine::applyLayers (int samples) noexcept
{
    bool anySolo = false;
    for (const auto& l : currentPatch.layer)
        anySolo = anySolo || (l.enabled && l.solo);
    const int hostSamples = samples <= 0 ? 0 : std::max (1, samples / factor);
    LayerSettings scratch;
    for (int l = 0; l < numLayers; ++l)
    {
        const auto li = static_cast<std::size_t> (l);
        const LayerSettings* use = &currentPatch.layer[li];
        if (snapshotInUse > 0)
        {
            scratch = *use;
            Snapshot::restore (currentPatch.snapshots[static_cast<std::size_t> (snapshotInUse - 1)].value[li], scratch);
            for (auto& o : scratch.osc)
                o.level = clampf (o.level, 0.0f, 1.0f);
            scratch.svf.cutoffHz = clampf (scratch.svf.cutoffHz, 20.0f, 20000.0f);
            scratch.ladder.cutoffHz = clampf (scratch.ladder.cutoffHz, 20.0f, 20000.0f);
            use = &scratch;
        }
        layers[li].apply (*use, internalRate > 0.0 ? internalRate : 96000.0, samples);

        const bool audible = ! use->mute && (! anySolo || use->solo);
        const double gain = audible ? OutputStage::gainFor (clampd (use->levelDb, -60.0, 6.0)) : 0.0;
        const double pan = clampd (use->pan, -1.0, 1.0);
        const double targets[2] = { gain * std::min (1.0, 1.0 - pan), gain * std::min (1.0, 1.0 + pan) };
        if (hostSamples == 0)
        {
            mixLeft[li].snap (targets[0]);
            mixRight[li].snap (targets[1]);
        }
        else
        {
            mixLeft[li].setTarget (targets[0], hostSamples);
            mixRight[li].setTarget (targets[1], hostSamples);
        }
        voiceFx[li].apply (use->fx, samples == 0);
        hostFx[li].apply (use->fx, timeSource.tempo(), samples == 0);
    }
}

void SynthEngine::setSnapshot (int which, int samples) noexcept
{
    if (which > 0 && ! currentPatch.snapshots[static_cast<std::size_t> (which - 1)].captured)
        which = 0;
    if (which == snapshotInUse)
        return;
    snapshotInUse = which;
    applyLayers (std::max (rampSamples, samples));
}

// ---------------------------------------------------------------- MIDI

void SynthEngine::handleMidi (const std::uint8_t* data, int size) noexcept
{
    if (data == nullptr || size < 1)
        return;
    switch (data[0])                    // F19: clock messages act at once, even during a switch
    {
        case 0xF8: timeSource.midiTick(); globals.tempo = timeSource.tempo(); return;
        case 0xFA: timeSource.midiStart(); return;
        case 0xFB: timeSource.midiContinue(); return;
        case 0xFC: timeSource.midiStop(); return;
        default: break;
    }
    if (size < 2 || ignoringMidi())
        return;
    const int status = data[0] & 0xF0;
    const int needed = (status == 0xC0 || status == 0xD0) ? 2 : 3;
    if (status < 0x80 || status == 0xF0 || size < needed)
        return;
    const int d1 = data[1];
    const int d2 = needed == 3 ? data[2] : 0;
    if (d1 > 127 || d2 > 127)
        return;
    if (queueDuringSwitch (data[0], d1, d2))
        return;

    pickUpPatch();
    switch (status)
    {
        case 0x90:
            if (d2 > 0) noteOn (d1, d2);
            else noteOff (d1);
            break;
        case 0x80:
            noteOff (d1);
            break;
        case 0xB0:
            controlChange (d1, d2);
            break;
        case 0xD0:
            channelPressure.setTarget (d1 / 127.0, rampSamples);
            break;
        case 0xA0:
            polyPressure[static_cast<std::size_t> (d1)] = static_cast<float> (d2 / 127.0);
            for (auto& v : voices)
                if (v.state == Voice::State::active && v.note == d1)
                    v.setPolyPressure (d2 / 127.0, rampSamples);
            break;
        case 0xE0:
        {
            const int bend = (d1 | (d2 << 7)) - 8192;
            pitchBend.setTarget (bend < 0 ? bend / 8192.0 : bend / 8191.0, rampSamples);
            break;
        }
        default:
            break;
    }
}

void SynthEngine::controlChange (int controller, int value) noexcept
{
    if (controller == 1)
        modWheel.setTarget (value / 127.0, rampSamples);
    else if (controller == 64)
        setSustainPedal (value >= 64);
    else if (controller == 120)
        allSoundOff();
    else if (controller == 121)
    {
        modWheel.setTarget (0.0, rampSamples);
        pitchBend.setTarget (0.0, rampSamples);
        channelPressure.setTarget (0.0, rampSamples);
        polyPressure.fill (0.0f);
        for (auto& v : voices)
            if (v.state == Voice::State::active)
                v.setPolyPressure (0.0, rampSamples);
        setSustainPedal (false);
    }
    else if (controller >= 123 && controller <= 127)
        allNotesOff();
}

void SynthEngine::setSustainPedal (bool down) noexcept
{
    pedalDown = down;
    if (down)
        return;
    for (int l = 0; l < numLayers; ++l)
        if (! currentPatch.layer[static_cast<std::size_t> (l)].arp.hold)
            arps[static_cast<std::size_t> (l)].dropReleased();
    for (auto& v : voices)
        if (v.state == Voice::State::active && v.pedalHeld)
            releaseVoice (v);
}

void SynthEngine::releaseVoice (Voice& v) noexcept
{
    v.release();
    v.releasedAt = ++serial;
    if (v.envelopeLevel (0) <= 0.0)       // released before it made any sound
        v.clear();
}

void SynthEngine::letGo (Voice& v) noexcept
{
    if (pedalDown)
    {
        v.keyDown = false;
        v.pedalHeld = true;
        v.pedalledAt = ++serial;
    }
    else
        releaseVoice (v);
}

void SynthEngine::fadeVoice (Voice& v) noexcept
{
    if (v.state != Voice::State::active)
        return;
    if (fadingVoiceCount() >= fadeSlots)
    {
        Voice* quietest = nullptr;
        for (auto& f : voices)
            if (f.state == Voice::State::fading && (quietest == nullptr || f.loudness() < quietest->loudness()))
                quietest = &f;
        if (quietest != nullptr)
        {
            quietest->clear();
            ++stats.fadeOverflows;
        }
    }
    v.startFade (fadeSamples);
}

void SynthEngine::fadeAll() noexcept
{
    for (auto& v : voices)
        fadeVoice (v);
}

void SynthEngine::fadeLayer (int layer) noexcept
{
    for (auto& v : voices)
        if (v.layer == layer)
            fadeVoice (v);
}

void SynthEngine::allSoundOff() noexcept
{
    for (auto& h : held)
        h.clear();
    resetPerformer();
    if (prepared && activeVoiceCount() + fadingVoiceCount() > 0)
        armSettle();
    fadeAll();
}

void SynthEngine::allNotesOff() noexcept
{
    releaseAllPerformerNotes();
    for (auto& h : held)
        h.clear();
    keyRoute.fill ({});
    for (auto& v : voices)
        if (v.state == Voice::State::active && v.keyDown)
            letGo (v);
}

// ---------------------------------------------------------------- Notes

long SynthEngine::glideSamples (int layer) const noexcept
{
    return std::lround (layers[static_cast<std::size_t> (layer)].settings.glideSeconds * internalRate);
}

Voice* SynthEngine::freeVoice() noexcept
{
    for (auto& v : voices)
        if (v.state == Voice::State::free)
            return &v;
    return nullptr;
}

// Order: releasing, then pedal-held, then key-held; oldest first; a whole note-layer group.
bool SynthEngine::stealOneGroup (std::uint64_t protectedGroup) noexcept
{
    const Voice* victim = nullptr;
    int victimClass = 3;
    std::uint64_t victimAge = std::numeric_limits<std::uint64_t>::max();
    for (const auto& v : voices)
    {
        if (v.state != Voice::State::active || v.group == protectedGroup)
            continue;
        const int cls = v.releasing ? 0 : (v.pedalHeld ? 1 : 2);
        const std::uint64_t age = cls == 0 ? v.releasedAt : (cls == 1 ? v.pedalledAt : v.startedAt);
        if (cls < victimClass || (cls == victimClass && age < victimAge))
        {
            victim = &v;
            victimClass = cls;
            victimAge = age;
        }
    }
    if (victim == nullptr)
        return false;
    const auto group = victim->group;
    const int layer = victim->layer;
    for (auto& v : voices)
        if (v.state == Voice::State::active && v.group == group && v.layer == layer)
            fadeVoice (v);
    return true;
}

void SynthEngine::noteOn (int note, int velocity) noexcept
{
    if (note < 0 || note > 127 || ignoringMidi())
        return;
    if (velocity <= 0)
    {
        noteOff (note);
        return;
    }
    if (queueDuringSwitch (0x90, note, std::min (velocity, 127)))
        return;
    pickUpPatch();
    keyboardOn (note, std::min (velocity, 127));
}

void SynthEngine::keyboardOn (int note, int velocity) noexcept
{
    const auto n = static_cast<std::size_t> (note);
    polyPressure[n] = 0.0f;
    const auto& s = currentPatch.sequencer;
    if (s.on && s.mode == SequencerMode::notes)
    {
        if (sequencerKeys.size == 0)
            steps.restart();                     // the first key starts the sequence
        sequencerKeys.add (note, velocity);
        keyRoute[n] = {};
        keyRoute[n].sequencer = true;
        return;
    }
    if (s.on && s.mode == SequencerMode::gateArp)
    {
        if (sequencerKeys.size == 0)
            steps.restart();
        sequencerKeys.add (note, velocity);
    }
    const Routed before = keyRoute[n];
    const Routed now = distribute (note, velocity);
    keyRoute[n] = { static_cast<std::uint8_t> (before.direct | now.direct),
                    static_cast<std::uint8_t> (before.arp | now.arp), false };
}

// Sends one note to every layer whose key range holds it: into its arpeggiator, or
// straight to the voices as one event (D023).
SynthEngine::Routed SynthEngine::distribute (int note, int velocity) noexcept
{
    Routed r;
    for (int l = 0; l < numLayers; ++l)
    {
        const auto& s = layers[static_cast<std::size_t> (l)].settings;
        if (! s.enabled || note < s.keyLow || note > s.keyHigh)
            continue;
        if (s.arp.on)
        {
            arps[static_cast<std::size_t> (l)].keyDown (note, velocity, s.arp.hold);
            r.arp = static_cast<std::uint8_t> (r.arp | (1u << l));
        }
        else
            r.direct = static_cast<std::uint8_t> (r.direct | (1u << l));
    }
    if (r.direct != 0)
        startNotes (note, velocity, r.direct);
    return r;
}

void SynthEngine::undistribute (int note, Routed r) noexcept
{
    for (int l = 0; l < numLayers; ++l)
        if ((r.arp & (1u << l)) != 0)
            arps[static_cast<std::size_t> (l)].keyUp (note, layers[static_cast<std::size_t> (l)].settings.arp.hold,
                                                    pedalDown);
    if (r.direct != 0)
        stopNotes (note, r.direct, true);
}

void SynthEngine::startNotes (int note, int velocity, unsigned layerMask) noexcept
{
    const double velocity01 = std::min (velocity, 127) / 127.0;
    std::array<bool, numLayers> overlaps {};
    for (int l = 0; l < numLayers; ++l)
        if ((layerMask & (1u << l)) != 0)
        {
            auto& h = held[static_cast<std::size_t> (l)];
            overlaps[static_cast<std::size_t> (l)] = h.size > 0;
            h.add (note, velocity);
        }

    const std::uint64_t event = ++serial;

    // How many voices each layer wants. Everyone gets one first; the rest are shared evenly.
    std::array<int, numLayers> want {}, share {};
    int available = pool;
    for (int l = 0; l < numLayers; ++l)
    {
        const auto& s = layers[static_cast<std::size_t> (l)].settings;
        want[static_cast<std::size_t> (l)] = s.enabled && (layerMask & (1u << l)) != 0 ? std::min (s.unison, pool) : 0;
        if (want[static_cast<std::size_t> (l)] > 0 && available > 0)
        {
            share[static_cast<std::size_t> (l)] = 1;
            --available;
        }
    }
    for (bool gave = true; gave && available > 0;)
    {
        gave = false;
        for (int l = 0; l < numLayers && available > 0; ++l)
            if (share[static_cast<std::size_t> (l)] < want[static_cast<std::size_t> (l)])
            {
                ++share[static_cast<std::size_t> (l)];
                --available;
                gave = true;
            }
    }

    // Reuse existing groups where possible and protect them from being stolen by this event.
    std::array<bool, numLayers> reused {};
    for (int l = 0; l < numLayers; ++l)
    {
        const auto li = static_cast<std::size_t> (l);
        if (share[li] == 0)
            continue;
        const bool single = layers[li].settings.mode != VoiceMode::poly;
        const auto belongs = [&] (const Voice& v)
        {
            return v.state == Voice::State::active && v.layer == l && (single || v.note == note);
        };
        int found = 0;
        for (const auto& v : voices)
            found += belongs (v) ? 1 : 0;
        reused[li] = found == share[li];
        for (auto& v : voices)
            if (belongs (v))
            {
                if (reused[li])
                    v.group = event;
                else
                    fadeVoice (v);
            }
    }

    int needed = 0;
    for (int l = 0; l < numLayers; ++l)
        needed += reused[static_cast<std::size_t> (l)] ? 0 : share[static_cast<std::size_t> (l)];
    // Reused voices are already counted as active.
    while (activeVoiceCount() + needed > pool)
        if (! stealOneGroup (event))
            break;

    for (int l = 0; l < numLayers; ++l)
    {
        const auto li = static_cast<std::size_t> (l);
        if (share[li] == 0)
            continue;
        const VoiceMode mode = layers[li].settings.mode;
        const bool retrigger = ! (mode == VoiceMode::legato && overlaps[li]);
        const bool glides = mode != VoiceMode::legato || overlaps[li];
        const long glide = glides ? glideSamples (l) : 0;

        if (reused[li])
        {
            for (auto& v : voices)
                if (v.state == Voice::State::active && v.layer == l && v.group == event)
                {
                    v.note = note;
                    v.glideTo (note, glide);
                    if (retrigger || v.releasing)        // a releasing voice must never stay silent
                        v.retrigger (velocity01, rampSamples);
                    v.setPolyPressure (0.0, rampSamples);
                    v.keyDown = true;
                    v.pedalHeld = v.releasing = false;
                    v.startedAt = event;
                }
        }
        else
        {
            const double from = (glide > 0 && lastNote[li] >= 0) ? lastNote[li] : note;
            for (int u = 0; u < share[li]; ++u)
            {
                if (activeVoiceCount() >= pool)
                    break;
                Voice* v = freeVoice();
                if (v == nullptr)
                    break;                    // cannot happen: pool + fade slots always leave one
                v->start (++seedCounter, note, velocity01, from, u, share[li], 0.0, layers[li]);
                v->layer = l;
                v->group = event;
                v->startedAt = event;
                v->keyDown = true;
                v->glideTo (note, glide);
            }
        }
        lastNote[li] = note;
    }
}

void SynthEngine::noteOff (int note) noexcept
{
    if (note < 0 || note > 127 || ignoringMidi())
        return;
    if (queueDuringSwitch (0x80, note, 0))
        return;
    pickUpPatch();
    keyboardOff (note);
}

void SynthEngine::keyboardOff (int note) noexcept
{
    const auto n = static_cast<std::size_t> (note);
    const Routed r = keyRoute[n];
    keyRoute[n] = {};
    sequencerKeys.remove (note);
    if (! r.sequencer)
        undistribute (note, r);
}

void SynthEngine::stopNotes (int note, unsigned layerMask, bool pedalApplies) noexcept
{
    for (int l = 0; l < numLayers; ++l)
        if ((layerMask & (1u << l)) != 0)
            held[static_cast<std::size_t> (l)].remove (note);
    const std::uint64_t event = ++serial;

    for (auto& v : voices)
    {
        if (v.state != Voice::State::active || ! v.keyDown || v.note != note || (layerMask & (1u << v.layer)) == 0)
            continue;
        const auto& s = layers[static_cast<std::size_t> (v.layer)].settings;
        const auto& stillHeld = held[static_cast<std::size_t> (v.layer)];
        if (s.mode != VoiceMode::poly && stillHeld.size > 0)
        {
            // Last-note priority: go back to the newest key still down, without retriggering.
            const int back = stillHeld.newest();
            v.note = back;
            v.glideTo (back, glideSamples (v.layer));
            v.setPolyPressure (polyPressure[static_cast<std::size_t> (back)], rampSamples);
            v.group = event;
        }
        else if (pedalApplies)
            letGo (v);
        else
            releaseVoice (v);
    }
}

// ---------------------------------------------------------------- Arpeggiator and sequencer

void SynthEngine::performerNoteOn (int note, int velocity, unsigned layerMask) noexcept
{
    startNotes (note, velocity, layerMask);
}

// An arpeggiator's own notes end when it says so; the pedal holds its keys instead.
void SynthEngine::performerNoteOff (int note, unsigned layerMask) noexcept
{
    stopNotes (note, layerMask, false);
}

void SynthEngine::stopSequencerNote() noexcept
{
    if (sequencerNote < 0)
        return;
    const int note = sequencerNote;
    sequencerNote = -1;
    const Routed r = sequencerRoute;
    sequencerRoute = {};
    for (int l = 0; l < numLayers; ++l)
        if ((r.arp & (1u << l)) != 0)
            arps[static_cast<std::size_t> (l)].keyUp (note, false, false);
    if (r.direct != 0)
        stopNotes (note, r.direct, false);
}

void SynthEngine::releaseAllPerformerNotes() noexcept
{
    stopSequencerNote();
    for (int l = 0; l < numLayers; ++l)
        arps[static_cast<std::size_t> (l)].reset (*this, 1u << l);
    sequencerKeys.clear();
    steps.restart();
}

// Forgets everything without ending notes: for use when the voices are being cleared or faded.
void SynthEngine::resetPerformer() noexcept
{
    struct Silent final : NoteSink
    {
        void performerNoteOn (int, int, unsigned) noexcept override {}
        void performerNoteOff (int, unsigned) noexcept override {}
    } nowhere;
    for (auto& a : arps)
        a.reset (nowhere, 0);
    steps.restart();
    sequencerKeys.clear();
    keyRoute.fill ({});
    sequencerRoute = {};
    sequencerNote = -1;
    sequencerNoteLeft = 0.0;
    snapshotInUse = 0;
}

bool SynthEngine::usesPerformer() const noexcept
{
    if (currentPatch.sequencer.on || sequencerNote >= 0 || snapshotInUse > 0)
        return true;
    for (const auto& l : layers)
        if (l.settings.arp.on)
            return true;
    return false;
}

// Once per host sample, before the voices are rendered.
void SynthEngine::perform() noexcept
{
    const bool interrupted = timeSource.takeDiscontinuity();
    if (! usesPerformer())
        return;
    if (interrupted)                             // start, stop or jump: nothing carries over
    {
        stopSequencerNote();
        for (int l = 0; l < numLayers; ++l)
            arps[static_cast<std::size_t> (l)].interrupt (*this, 1u << l);
        steps.restart();
    }
    const double advance = timeSource.tempo() / (60.0 * hostRate);
    const bool grid = timeSource.transportRunning();
    const double position = timeSource.quarters();
    const auto& s = currentPatch.sequencer;
    bool gated = false;
    int arpTranspose = 0;
    if (s.on)
    {
        if (sequencerNote >= 0 && (sequencerNoteLeft -= advance) <= 1.0e-9)
            stopSequencerNote();
        if (sequencerKeys.size == 0)
        {
            stopSequencerNote();
            steps.restart();
            setSnapshot (0, static_cast<int> (s.slewSeconds * internalRate));
        }
        else
        {
            double into = 0.0;
            if (steps.tick (s, grid, position, advance, into))
            {
                const auto& step = s.step[static_cast<std::size_t> (steps.currentStep())];
                setSnapshot (step.snapshot, static_cast<int> (s.slewSeconds * internalRate));
                if (s.mode == SequencerMode::notes)
                {
                    stopSequencerNote();
                    if (step.gate)
                    {
                        const int root = s.keyTranspose ? sequencerKeys.newest() : 60;
                        const int note = std::min (127, std::max (0, root + step.transpose));
                        sequencerNote = note;
                        sequencerNoteLeft = arpQuarters[s.rate] * std::min (static_cast<double> (s.gateLength), 0.995);
                        sequencerRoute = distribute (note, sequencerKeys.newestVelocity());
                    }
                }
            }
            if (s.mode == SequencerMode::gateArp)
            {
                gated = ! steps.gate();
                // Key transpose in gate mode: the step's offset is added to the arpeggio.
                arpTranspose = s.keyTranspose ? steps.transpose() : 0;
            }
        }
    }
    else
        setSnapshot (0, rampSamples);
    for (int l = 0; l < numLayers; ++l)
    {
        const auto& settings = layers[static_cast<std::size_t> (l)].settings;
        if (settings.enabled && settings.arp.on)
            arps[static_cast<std::size_t> (l)].tick (*this, 1u << l, settings.arp, grid, position, advance,
                                                    gated, arpTranspose);
    }
}

void SynthEngine::describe (int layer, DisplaySnapshot& out) const noexcept
{
    layer = layer < 0 ? 0 : (layer >= numLayers ? numLayers - 1 : layer);
    out.layer = layer;
    // The newest note still held; if none is, the newest voice still sounding. With
    // unison, its first voice.
    const Voice* chosen = nullptr;
    bool chosenHeld = false;
    for (const auto& v : voices)
    {
        if (v.state != Voice::State::active || v.layer != layer)
            continue;
        const bool down = v.keyDown;
        const bool better = chosen == nullptr || (down && ! chosenHeld)
                            || (down == chosenHeld && (v.startedAt > chosen->startedAt
                                || (v.startedAt == chosen->startedAt && v.unisonIndex() < chosen->unisonIndex())));
        if (better)
        {
            chosen = &v;
            chosenHeld = down;
        }
    }
    out.voice = chosen != nullptr && bypass == Bypass::off;
    if (out.voice)
        chosen->describe (layers[static_cast<std::size_t> (layer)], globals, out);
    else
    {
        out.destination.fill (0.0f);
        out.source.fill (0.0f);
        out.route.fill (0.0f);
        out.lfoHz.fill (0.0f);
    }
    out.modWheel = static_cast<float> (modWheel.targetValue());
    out.pitchBend = static_cast<float> (pitchBend.targetValue());
    for (int b = 0; b < numMultibandBands; ++b)
        out.multibandReductionDb[static_cast<std::size_t> (b)] = static_cast<float> (multibandHold[static_cast<std::size_t> (b)]);
    out.outputPeakDb = outputPeakHold > 1.0e-5 ? static_cast<float> (20.0 * std::log10 (outputPeakHold)) : -100.0f;
    out.multibandOn = currentPatch.multiband.on;
    out.multibandAuto = currentPatch.multiband.automatic;
    out.tempo = static_cast<float> (timeSource.tempo());
    out.clockInUse = static_cast<int> (timeSource.inUse());
    out.midiClockPresent = timeSource.midiPresent();
    out.transportRunning = timeSource.transportRunning();
    for (int l = 0; l < numLayers; ++l)
    {
        const auto li = static_cast<std::size_t> (l);
        out.arpStep[li] = layers[li].settings.arp.on ? arps[li].currentStep() : -1;
        out.delaySeconds[li] = static_cast<float> (hostFx[li].delaySamples() / (hostRate > 0.0 ? hostRate : 48000.0));
        out.delayHalvings[li] = hostFx[li].halvings();
    }
    out.sequencerStep = currentPatch.sequencer.on && sequencerKeys.size > 0 ? steps.currentStep() : -1;
}

void SynthEngine::setDisplayHold (bool shouldHold) noexcept
{
    if (shouldHold && ! holdDisplay)
    {
        multibandHold.fill (0.0);
        outputPeakHold = 0.0;
    }
    holdDisplay = shouldHold;
}

// ---------------------------------------------------------------- Audio

int SynthEngine::activeVoiceCount() const noexcept
{
    int n = 0;
    for (const auto& v : voices)
        n += v.state == Voice::State::active ? 1 : 0;
    return n;
}

int SynthEngine::fadingVoiceCount() const noexcept
{
    int n = 0;
    for (const auto& v : voices)
        n += v.state == Voice::State::fading ? 1 : 0;
    return n;
}

int SynthEngine::activeVoiceCount (int layer, int note) const noexcept
{
    int n = 0;
    for (const auto& v : voices)
        n += (v.state == Voice::State::active && v.layer == layer && v.note == note) ? 1 : 0;
    return n;
}

void SynthEngine::injectVoiceFaultForTest() noexcept
{
    for (auto& v : voices)
        if (v.state == Voice::State::active)
        {
            v.injectFaultForTest();
            return;
        }
}

void SynthEngine::renderOne (float& left, float& right) noexcept
{
    float bus[numLayers][2][4] {};
    bool sounding[numLayers] {};

    std::array<int, totalVoices> live;
    int liveCount = 0;
    for (int i = 0; i < totalVoices; ++i)
        if (voices[static_cast<std::size_t> (i)].state != Voice::State::free)
        {
            live[static_cast<std::size_t> (liveCount++)] = i;
            sounding[voices[static_cast<std::size_t> (i)].layer] = true;
        }

    for (int p = 0; p < factor; ++p)
    {
        globals.modWheel = modWheel.tick();
        globals.pitchBend = pitchBend.tick();
        globals.channelPressure = channelPressure.tick();
        globals.bendRange = bendRange.tick();
        globals.padX = padX.tick();
        globals.padY = padY.tick();
        for (auto& l : layers)
            l.tick (rampSamples);

        // Three passes: voices do not affect each other, so this sounds the same as one
        // pass, and the short filter loop is faster. A voice can only end in the last pass.
        int running = 0;
        for (int i = 0; i < liveCount; ++i)
        {
            const int index = live[static_cast<std::size_t> (i)];
            Voice& v = voices[static_cast<std::size_t> (index)];
            if (v.state == Voice::State::free)
                continue;
            v.beginSample (layers[static_cast<std::size_t> (v.layer)], globals, internalRate, rampSamples,
                           frames[static_cast<std::size_t> (running)]);
            live[static_cast<std::size_t> (running++)] = index;
        }
        liveCount = running;

        std::array<double, totalVoices> filtered;
        for (int i = 0; i < liveCount; ++i)
        {
            const auto n = static_cast<std::size_t> (i);
            filtered[n] = voices[static_cast<std::size_t> (live[n])].filterSample (frames[n]);
        }

        for (int i = 0; i < liveCount; ++i)
        {
            const auto n = static_cast<std::size_t> (i);
            Voice& v = voices[static_cast<std::size_t> (live[n])];
            bool faulted = false;
            const int layer = v.layer;
            v.finishSample (frames[n], filtered[n], bus[layer][0][p], bus[layer][1][p], faulted);
            if (faulted)
                ++stats.voiceFaults;
        }
    }

    left = right = 0.0f;
    const int flush = decimatorType == DecimatorType::linearPhaseFir ? firTail : iirTail;
    const double quarters = timeSource.quarters(), tempo = timeSource.tempo();
    for (int l = 0; l < numLayers; ++l)
    {
        const auto li = static_cast<std::size_t> (l);
        // Voice-rate effects run while the layer has voices or its downsampler is emptying.
        const bool running = sounding[l] || tail[li] > 0;
        float layerLeft = 0.0f, layerRight = 0.0f;
        bool produced = false;
        if (running && voiceFx[li].isActive())
        {
            float ringing = 0.0f;
            for (int p = 0; p < factor; ++p)
            {
                voiceFx[li].process (bus[l][0][p], bus[l][1][p]);
                ringing = std::max (ringing, std::max (std::abs (bus[l][0][p]), std::abs (bus[l][1][p])));
            }
            if (! sounding[l] && ringing > 1.0e-6f)
                tail[li] = flush;                    // a filter still ringing keeps the layer awake
        }
        if (sounding[l])
            tail[li] = flush;
        if (running)
        {
            if (! sounding[l] && --tail[li] <= 0)
            {
                tail[li] = 0;
                decimateLeft[li].reset();       // so an idle layer is exact digital zero
                decimateRight[li].reset();
                voiceFx[li].reset();
            }
            else
            {
                layerLeft = decimateLeft[li].process (bus[l][0]);
                layerRight = decimateRight[li].process (bus[l][1]);
                produced = true;
            }
        }
        if (hostFx[li].isActive())
        {
            if (produced && (layerLeft != 0.0f || layerRight != 0.0f))
            {
                effectLive[li] = true;
                effectQuiet[li] = 0;
            }
            if (effectLive[li])
            {
                hostFx[li].process (layerLeft, layerRight, quarters, tempo);
                produced = true;
                // 2.5 s of near silence (longer than the longest delay): the tail is over.
                if (std::max (std::abs (layerLeft), std::abs (layerRight)) < 1.0e-6f)
                {
                    if (++effectQuiet[li] > static_cast<int> (2.5 * hostRate))
                    {
                        hostFx[li].reset();
                        effectLive[li] = false;
                        effectQuiet[li] = 0;
                    }
                }
                else
                    effectQuiet[li] = 0;
            }
        }
        else if (effectLive[li])
        {
            hostFx[li].reset();
            effectLive[li] = false;
        }
        const double gainLeft = mixLeft[li].tick(), gainRight = mixRight[li].tick();
        if (! produced)
            continue;
        if (gainLeft != 1.0) layerLeft = static_cast<float> (layerLeft * gainLeft);
        if (gainRight != 1.0) layerRight = static_cast<float> (layerRight * gainRight);
        left += layerLeft;
        right += layerRight;
    }
    if (reverb.isActive())
        reverb.process (left, right);
    const bool finite = output.process (left, right);
    if (holdDisplay)
    {
        for (int b = 0; b < numMultibandBands; ++b)
        {
            auto& h = multibandHold[static_cast<std::size_t> (b)];
            h = std::max (output.multiband.reductionDb (b), std::max (0.0, h - holdFallDb));
        }
        const double outPeak = std::max (std::abs (static_cast<double> (left)), std::abs (static_cast<double> (right)));
        outputPeakHold = std::max (outPeak, outputPeakHold / holdRise);
    }
    if (! finite)
    {
        ++stats.outputFaults;
        for (int l = 0; l < numLayers; ++l)
        {
            decimateLeft[static_cast<std::size_t> (l)].reset();
            decimateRight[static_cast<std::size_t> (l)].reset();
            hostFx[static_cast<std::size_t> (l)].reset();
            voiceFx[static_cast<std::size_t> (l)].reset();
        }
        reverb.reset();
    }
}

void SynthEngine::render (float* left, float* right, int numSamples) noexcept
{
    if (prepared)
        pickUpPatch();
    for (int i = 0; i < numSamples; ++i)
    {
        float l = 0.0f, r = 0.0f;
        if (prepared && bypass != Bypass::silent)
        {
            timeSource.advance();
            globals.tempo = timeSource.tempo();
            if (! switching && bypass == Bypass::off)
                perform();
            renderOne (l, r);
            // Checked after the sample, so the fade is complete before the new sound starts.
            if (switching && ! switchWaitsForBypass && (--switchSamplesLeft <= 0 || fadingVoiceCount() == 0))
                finishSwitch();
            if (settlePending && (--settleSamplesLeft <= 0 || fadingVoiceCount() == 0))
            {
                settlePending = false;
                output.settleAfterSwitch();
            }
            if (bypass == Bypass::fading)
            {
                bypassCurve *= bypassRatio;
                const double g = --bypassLeft > 0 ? (bypassCurveEnd - bypassCurve) / (bypassCurveEnd - 1.0) : 0.0;
                l = g > 0.0 ? static_cast<float> (l * g) : 0.0f;
                r = g > 0.0 ? static_cast<float> (r * g) : 0.0f;
                if (bypassLeft <= 0)
                {
                    clearSound();
                    bypass = bypassRequested ? Bypass::silent : Bypass::off;
                }
            }
        }
        if (left != nullptr)  left[i] = l;
        if (right != nullptr) right[i] = r;
    }
}
} // namespace synth
