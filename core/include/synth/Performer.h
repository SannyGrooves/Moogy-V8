#pragma once
// F17 arpeggiators (one per layer) and F18 sequencer (one, shared). Audio thread only;
// fixed size, no allocation. It sits between the keyboard and the voices:
//
//   keys -> sequencer (when on, in Notes mode) -> each layer: arpeggiator (when on) -> voices
//
// Every note it starts has an end that it also owns, and all of them end at once when the
// transport stops or jumps, a part is switched off or a sound is loaded, so none can stick.
#include "synth/Clock.h"
#include "synth/Math.h"
#include "synth/Patch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace synth
{
// What the performer asks of the engine. `layers` is a bit per layer.
class NoteSink
{
public:
    virtual ~NoteSink() = default;
    virtual void performerNoteOn (int note, int velocity, unsigned layers) noexcept = 0;
    virtual void performerNoteOff (int note, unsigned layers) noexcept = 0;
};

// Keys held, oldest first.
struct NoteList
{
    std::array<std::uint8_t, 128> note {}, velocity {};
    int size = 0;

    bool remove (int n) noexcept
    {
        for (int i = 0; i < size; ++i)
            if (note[static_cast<std::size_t> (i)] == n)
            {
                for (int j = i; j + 1 < size; ++j)
                {
                    note[static_cast<std::size_t> (j)] = note[static_cast<std::size_t> (j + 1)];
                    velocity[static_cast<std::size_t> (j)] = velocity[static_cast<std::size_t> (j + 1)];
                }
                --size;
                return true;
            }
        return false;
    }
    void add (int n, int v) noexcept
    {
        remove (n);
        note[static_cast<std::size_t> (size)] = static_cast<std::uint8_t> (n);
        velocity[static_cast<std::size_t> (size)] = static_cast<std::uint8_t> (v);
        ++size;
    }
    void clear() noexcept { size = 0; }
    int newest() const noexcept         { return size > 0 ? note[static_cast<std::size_t> (size - 1)] : -1; }
    int newestVelocity() const noexcept { return size > 0 ? velocity[static_cast<std::size_t> (size - 1)] : 0; }
};

// Splits time into steps: the song grid while a transport runs, otherwise its own clock
// that starts at the first key.
class StepClock
{
public:
    void restart() noexcept
    {
        started = false;
        elapsed = 0.0;
        index = -1;
    }
    // Moves on by `advance` quarters. Returns true when a new step begins now; `step` is
    // its number and `into` how far into it we are, in quarters.
    bool tick (bool gridRunning, double songQuarters, double advance, double length, long long& step, double& into) noexcept
    {
        long long now = 0;
        if (gridRunning)
        {
            now = static_cast<long long> (std::floor (songQuarters / length + 1.0e-7));
            into = songQuarters - static_cast<double> (now) * length;
        }
        else
        {
            if (started)
                elapsed += advance;
            now = static_cast<long long> (std::floor (elapsed / length + 1.0e-7));
            into = elapsed - static_cast<double> (now) * length;
        }
        step = now;
        const bool fresh = ! started || now != index;
        started = true;
        index = now;
        return fresh;
    }

private:
    double elapsed = 0.0;
    long long index = -1;
    bool started = false;
};

// Notes that are sounding, and how long each still has, in quarter notes.
class Arpeggiator
{
public:
    void reset (NoteSink& sink, unsigned layer) noexcept
    {
        silence (sink, layer);
        keys.clear();
        physical.clear();
        restartPattern();
    }

    void keyDown (int note, int velocity, bool hold) noexcept
    {
        if (hold && physical.size == 0)
            keys.clear();                       // a new chord replaces the held one
        if (keys.size == 0)
            restartPattern();
        physical.add (note, velocity);
        keys.add (note, velocity);
    }
    void keyUp (int note, bool hold, bool pedal) noexcept
    {
        physical.remove (note);
        if (! hold && ! pedal)
            keys.remove (note);
    }
    // Hold or the pedal let go: keep only the keys that are still down.
    void dropReleased() noexcept
    {
        NoteList kept;
        for (int i = 0; i < keys.size; ++i)
            for (int j = 0; j < physical.size; ++j)
                if (physical.note[static_cast<std::size_t> (j)] == keys.note[static_cast<std::size_t> (i)])
                    kept.add (keys.note[static_cast<std::size_t> (i)], keys.velocity[static_cast<std::size_t> (i)]);
        keys = kept;
    }

    // Ends everything sounding and starts the pattern again, keeping the keys.
    void interrupt (NoteSink& sink, unsigned layer) noexcept
    {
        silence (sink, layer);
        restartPattern();
    }

    // `gated` mutes the step (the sequencer's arpeggiator gating); `transpose` shifts notes.
    void tick (NoteSink& sink, unsigned layer, const ArpSettings& s, bool gridRunning, double songQuarters,
               double advance, bool gated, int transpose) noexcept
    {
        if (soundingCount > 0)
            remaining -= advance;
        if (soundingCount > 0 && remaining <= 1.0e-9)
            silence (sink, layer);

        if (keys.size == 0)
        {
            silence (sink, layer);
            restartPattern();
            return;
        }
        const double length = arpQuarters[s.rate];
        long long step = 0;
        double into = 0.0;
        if (clock.tick (gridRunning, songQuarters, advance, length, step, into))
        {
            const long long position = gridRunning ? step : played;
            lane = static_cast<int> (((position % s.length) + s.length) % s.length);
            kind = s.step[static_cast<std::size_t> (lane)];
            ++played;
            subStep = 0;
            if (gated || kind == ArpStep::rest)
                silence (sink, layer);
            else if (kind == ArpStep::tie)
            {
                if (soundingCount > 0)
                    remaining = tiesOn (s, length);
            }
            else
            {
                silence (sink, layer);
                ratchets = kind == ArpStep::ratchet2 ? 2 : (kind == ArpStep::ratchet3 ? 3 : (kind == ArpStep::ratchet4 ? 4 : 1));
                chooseNotes (s, transpose);
                start (sink, layer, s, length);
            }
        }
        else if (ratchets > 1 && ! gated && kind != ArpStep::rest && kind != ArpStep::tie)
        {
            const int sub = std::min (ratchets - 1, static_cast<int> (into / (length / ratchets)));
            if (sub > subStep)
            {
                subStep = sub;
                silence (sink, layer);
                start (sink, layer, s, length);
            }
        }
    }

    int currentStep() const noexcept   { return keys.size > 0 ? lane : -1; }
    int heldKeys() const noexcept      { return keys.size; }
    int soundingNotes() const noexcept { return soundingCount; }

private:
    void restartPattern() noexcept
    {
        clock.restart();
        played = 0;
        noteIndex = 0;
        lane = 0;
        ratchets = 1;
        random.seed (0x41525031u);
    }

    void silence (NoteSink& sink, unsigned layer) noexcept
    {
        const int n = soundingCount;
        soundingCount = 0;
        for (int i = 0; i < n; ++i)
            sink.performerNoteOff (sounding[static_cast<std::size_t> (i)], layer);
    }

    // A note followed by ties lasts through them, then ends at its gate.
    double tiesOn (const ArpSettings& s, double length) const noexcept
    {
        const bool more = s.step[static_cast<std::size_t> ((lane + 1) % s.length)] == ArpStep::tie;
        return more ? length * 1.5 : length * s.gate;
    }

    void start (NoteSink& sink, unsigned layer, const ArpSettings& s, double length) noexcept
    {
        const bool tied = ratchets == 1 && s.step[static_cast<std::size_t> ((lane + 1) % s.length)] == ArpStep::tie;
        remaining = tied ? length * 1.5 : (length / ratchets) * std::min (static_cast<double> (s.gate), 0.995);
        soundingCount = chosenCount;
        for (int i = 0; i < chosenCount; ++i)
        {
            sounding[static_cast<std::size_t> (i)] = chosen[static_cast<std::size_t> (i)];
            sink.performerNoteOn (chosen[static_cast<std::size_t> (i)], chosenVelocity[static_cast<std::size_t> (i)], layer);
        }
    }

    void chooseNotes (const ArpSettings& s, int transpose) noexcept
    {
        const int n = keys.size;
        std::array<int, 128> order {};
        for (int i = 0; i < n; ++i)
            order[static_cast<std::size_t> (i)] = i;
        if (s.mode != ArpMode::asPlayed)
            std::sort (order.begin(), order.begin() + n, [this] (int a, int b)
            { return keys.note[static_cast<std::size_t> (a)] < keys.note[static_cast<std::size_t> (b)]; });

        const auto pick = [this, transpose] (int slot, int key, int octave) noexcept
        {
            const int note = keys.note[static_cast<std::size_t> (key)] + 12 * octave + transpose;
            chosen[static_cast<std::size_t> (slot)] = note < 0 ? 0 : (note > 127 ? 127 : note);
            chosenVelocity[static_cast<std::size_t> (slot)] = keys.velocity[static_cast<std::size_t> (key)];
        };
        const long long total = static_cast<long long> (n) * s.octaves;
        if (s.mode == ArpMode::chord)
        {
            chosenCount = std::min (n, static_cast<int> (chosen.size()));
            for (int i = 0; i < chosenCount; ++i)
                pick (i, order[static_cast<std::size_t> (i)], static_cast<int> (noteIndex % s.octaves));
        }
        else
        {
            long long at = 0;
            if (s.mode == ArpMode::down)
                at = total - 1 - (noteIndex % total);
            else if (s.mode == ArpMode::upDown && total > 1)
            {
                const long long cycle = 2 * total - 2;            // the ends are not repeated
                const long long k = noteIndex % cycle;
                at = k < total ? k : cycle - k;
            }
            else if (s.mode == ArpMode::random)
                at = static_cast<long long> (random.next() % static_cast<std::uint64_t> (total));
            else
                at = noteIndex % total;
            chosenCount = 1;
            pick (0, order[static_cast<std::size_t> (at % n)], static_cast<int> (at / n));
        }
        ++noteIndex;
    }

    NoteList keys, physical;
    StepClock clock;
    Random random;
    static constexpr int maxChord = 16;
    std::array<int, maxChord> sounding {}, chosen {}, chosenVelocity {};
    double remaining = 0.0;
    long long played = 0, noteIndex = 0;
    int soundingCount = 0, chosenCount = 0, lane = 0, ratchets = 1, subStep = 0;
    ArpStep kind = ArpStep::play;
};

class Sequencer
{
public:
    void restart() noexcept
    {
        clock.restart();
        lane = -1;
        gateOpen = true;
        transposeNow = 0;
    }

    // Returns true when a new step has just begun. `playing` is false with no key held.
    bool tick (const SequencerSettings& s, bool gridRunning, double songQuarters, double advance,
               double& into) noexcept
    {
        long long step = 0;
        if (! clock.tick (gridRunning, songQuarters, advance, arpQuarters[s.rate], step, into))
            return false;
        lane = static_cast<int> (((step % s.steps) + s.steps) % s.steps);
        gateOpen = s.step[static_cast<std::size_t> (lane)].gate;
        transposeNow = s.step[static_cast<std::size_t> (lane)].transpose;
        return true;
    }

    int currentStep() const noexcept  { return lane; }
    bool gate() const noexcept        { return gateOpen; }
    int transpose() const noexcept    { return transposeNow; }

private:
    StepClock clock;
    int lane = -1, transposeNow = 0;
    bool gateOpen = true;
};
} // namespace synth
