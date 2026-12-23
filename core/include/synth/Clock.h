#pragma once
// F19: where tempo and song position come from. Audio thread only; fixed size.
//
//   Host      the host's tempo and transport; the internal tempo if the host gives none.
//             This is the default and behaves like the builds before F19.
//   Auto      a running MIDI clock first, then the host, then the internal tempo.
//   MIDI      MIDI clock; the internal tempo while none arrives (shown as unavailable).
//   Internal  the internal-only lock: host tempo, transport and MIDI clock are ignored.
#include "synth/Lfo.h"
#include "synth/Patch.h"

#include <array>
#include <cmath>

namespace synth
{
class Clock
{
public:
    static constexpr double silenceSeconds = 0.5;      // no tick for this long: no MIDI clock
    static constexpr double jumpQuarters = 0.05;       // a larger step in position is a jump

    void prepare (double newRate) noexcept
    {
        rate = newRate > 0.0 ? newRate : 48000.0;
        reset();
    }

    void reset() noexcept
    {
        ticksSeen = 0;
        intervalAt = 0;
        sinceTick = 1.0e12;
        midiBpm = 0.0;
        midiRunning = false;
        midiPosition = 0.0;
        midiNextIsFirst = false;
        position = 0.0;
        jumped = false;
        wasRunning = false;
        update();
    }

    void setSource (ClockSource s, double internalBpm) noexcept
    {
        const auto before = active();
        chosen = s;
        internal = clampd (std::isfinite (internalBpm) ? internalBpm : 120.0, minTempo, maxTempo);
        if (active() != before)
            jumped = true;
        update();
    }

    // The host's tempo only, as in a host with no transport information.
    void setHostTempo (double bpm) noexcept
    {
        if (! std::isfinite (bpm))
            return;
        hostHasTempo = true;
        hostBpm = clampd (bpm, minTempo, maxTempo);
        update();
    }

    // Once at the start of each block. `quarters` is the song position in quarter notes.
    void setHostTransport (bool hasTempo, double bpm, bool playing, bool hasPosition, double quarters) noexcept
    {
        const bool usingHost = active() == ClockSource::host;
        hostHasTempo = hasTempo && std::isfinite (bpm) && bpm > 0.0;
        if (hostHasTempo)
            hostBpm = clampd (bpm, minTempo, maxTempo);
        const bool nowPlaying = playing && hasPosition && std::isfinite (quarters);
        if (nowPlaying)
        {
            if (usingHost && hostPlaying && std::abs (quarters - hostPosition) > jumpQuarters)
                jumped = true;
            hostPosition = quarters;
        }
        hostPlaying = nowPlaying;
        update();
    }

    void midiTick() noexcept
    {
        if (sinceTick < silenceSeconds * rate && sinceTick > 0.0)
        {
            intervals[static_cast<std::size_t> (intervalAt)] = sinceTick;
            intervalAt = (intervalAt + 1) % static_cast<int> (intervals.size());
            if (ticksSeen < static_cast<int> (intervals.size()))
                ++ticksSeen;
            double sum = 0.0;
            for (int i = 0; i < ticksSeen; ++i)
                sum += intervals[static_cast<std::size_t> (i)];
            midiBpm = clampd (60.0 * rate * ticksSeen / (24.0 * sum), minTempo, maxTempo);
        }
        else
            ticksSeen = intervalAt = 0;
        sinceTick = 0.0;
        if (midiRunning)
        {
            if (midiNextIsFirst)
                midiNextIsFirst = false;                // the first tick after Start is the downbeat
            else
                midiTicks += 1;
            midiPosition = midiStartPosition + static_cast<double> (midiTicks) / 24.0;
        }
        update();
    }

    void midiStart() noexcept       { midiStartPosition = 0.0; begin(); }
    void midiContinue() noexcept    { midiStartPosition = midiPosition; begin(); }
    void midiStop() noexcept
    {
        midiRunning = false;
        update();
    }

    // One host-rate sample.
    void advance() noexcept
    {
        const bool wasPresent = midiPresent();
        sinceTick += 1.0;
        if (wasPresent && ! midiPresent())
        {
            midiBpm = 0.0;
            midiRunning = false;
            ticksSeen = intervalAt = 0;
            update();
        }
        const double step = tempoNow / (60.0 * rate);
        if (running)
        {
            if (current == ClockSource::host)
            {
                position = hostPosition;
                hostPosition += step;
            }
            else
            {
                // Between ticks the position moves on at the measured speed, but never past
                // where the next tick belongs.
                position = std::min (std::max (position + step, midiPosition), midiPosition + 1.0 / 24.0 - 1.0e-6);
            }
        }
        else
            position += step;                            // free running, for tempo-timed effects
    }

    double tempo() const noexcept            { return tempoNow; }
    bool transportRunning() const noexcept   { return running; }
    double quarters() const noexcept         { return position; }
    ClockSource inUse() const noexcept       { return current; }       // host, midi or internal
    ClockSource selected() const noexcept    { return chosen; }
    bool midiPresent() const noexcept        { return midiBpm > 0.0 && sinceTick < silenceSeconds * rate; }
    bool hostGivesTempo() const noexcept     { return hostHasTempo; }
    // True once after the transport started, stopped or jumped, or the source changed.
    bool takeDiscontinuity() noexcept
    {
        const bool result = jumped || running != wasRunning;
        jumped = false;
        wasRunning = running;
        return result;
    }

private:
    ClockSource active() const noexcept
    {
        if (chosen == ClockSource::internal)
            return ClockSource::internal;
        if ((chosen == ClockSource::midi || chosen == ClockSource::automatic) && midiPresent())
            return ClockSource::midi;
        if (chosen != ClockSource::midi && hostHasTempo)
            return ClockSource::host;
        return ClockSource::internal;
    }

    void update() noexcept
    {
        const auto next = active();
        if (next != current)
            jumped = true;
        current = next;
        tempoNow = current == ClockSource::midi ? midiBpm : (current == ClockSource::host ? hostBpm : internal);
        running = (current == ClockSource::host && hostPlaying) || (current == ClockSource::midi && midiRunning);
    }

    void begin() noexcept
    {
        midiRunning = true;
        midiNextIsFirst = true;
        midiTicks = 0;
        midiPosition = midiStartPosition;
        if (current == ClockSource::midi)
        {
            position = midiPosition;
            jumped = true;
        }
        update();
    }

    std::array<double, 24> intervals {};
    ClockSource chosen = ClockSource::host, current = ClockSource::internal;
    double rate = 48000.0, internal = 120.0, hostBpm = 120.0, midiBpm = 0.0, tempoNow = 120.0;
    double hostPosition = 0.0, midiPosition = 0.0, midiStartPosition = 0.0, position = 0.0, sinceTick = 1.0e12;
    long long midiTicks = 0;
    int ticksSeen = 0, intervalAt = 0;
    bool hostHasTempo = false, hostPlaying = false, midiRunning = false, midiNextIsFirst = false;
    bool running = false, wasRunning = false, jumped = false;
};
} // namespace synth
