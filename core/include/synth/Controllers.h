#pragma once
// MIDI CC learn (F22, docs/PHASE_22_24_PLAN.md): which controller moves which control.
// Plain data of a fixed size, so the audio thread can be handed a copy without locks.
// HOW TO CHANGE the rules: change them here, then run the `controllers` test.
#include "synth/Parameters.h"

#include <array>
#include <type_traits>

namespace synth::controllers
{
constexpr int maximumMappings = 64;

// Controllers with a fixed meaning. They are never learned and keep that meaning:
// bank select (0, 32), mod wheel (1), data entry (6, 38), sustain (64),
// RPN and NRPN (96 to 101) and channel mode (120 to 127).
inline constexpr bool isReserved (int controller) noexcept
{
    return controller == 0 || controller == 1 || controller == 6 || controller == 32 || controller == 38
           || controller == 64 || (controller >= 96 && controller <= 101) || controller >= 120;
}

// The control's position, 0 to 1, for a value of 0 to 127: 64 is the exact middle.
inline float positionFor (int value) noexcept
{
    if (value <= 0) return 0.0f;
    if (value >= 127) return 1.0f;
    // Worked out in double and rounded once.
    return static_cast<float> (value <= 64 ? value / 128.0 : 0.5 + (value - 64) / 126.0);
}

struct Mapping
{
    int channel = 1;              // 1..16
    int controller = 0;           // 0..127, not reserved
    int parameter = 0;            // index into params::table()

    bool isValid() const noexcept
    {
        return channel >= 1 && channel <= 16 && controller >= 0 && controller <= 127 && ! isReserved (controller)
               && parameter >= 0 && parameter < params::count;
    }
    bool operator== (const Mapping& o) const noexcept
    {
        return channel == o.channel && controller == o.controller && parameter == o.parameter;
    }
};

enum class AddOutcome { added, unchanged, invalid, full };

struct AddResult
{
    AddOutcome outcome = AddOutcome::invalid;
    // What the new mapping replaced, or -1.
    int controlThatLostItsController = -1;     // a parameter this controller moved before
    int oldChannel = 0, oldController = -1;    // the controller this control had before
};

// One controller (channel and number) moves one control, and a control has one controller.
struct Table
{
    std::array<Mapping, maximumMappings> items {};
    int count = 0;

    int indexOf (int channel, int controller) const noexcept
    {
        for (int i = 0; i < count; ++i)
        {
            const auto& m = items[static_cast<std::size_t> (i)];
            if (m.controller == controller && m.channel == channel)
                return i;
        }
        return -1;
    }
    int indexOfParameter (int parameter) const noexcept
    {
        for (int i = 0; i < count; ++i)
            if (items[static_cast<std::size_t> (i)].parameter == parameter)
                return i;
        return -1;
    }
    void removeAt (int index) noexcept
    {
        if (index < 0 || index >= count)
            return;
        for (int i = index; i + 1 < count; ++i)
            items[static_cast<std::size_t> (i)] = items[static_cast<std::size_t> (i + 1)];
        items[static_cast<std::size_t> (--count)] = {};
    }
    // Replaces whatever used this controller or this control. Order: oldest first.
    AddResult add (const Mapping& next) noexcept
    {
        AddResult result;
        if (! next.isValid())
            return result;
        const int sameController = indexOf (next.channel, next.controller);
        const int sameControl = indexOfParameter (next.parameter);
        if (sameController >= 0 && sameController == sameControl)
        {
            result.outcome = AddOutcome::unchanged;
            return result;
        }
        if (sameController < 0 && sameControl < 0 && count >= maximumMappings)
        {
            result.outcome = AddOutcome::full;
            return result;
        }
        if (sameControl >= 0)
        {
            result.oldChannel = items[static_cast<std::size_t> (sameControl)].channel;
            result.oldController = items[static_cast<std::size_t> (sameControl)].controller;
        }
        if (sameController >= 0)
            result.controlThatLostItsController = items[static_cast<std::size_t> (sameController)].parameter;
        // The higher index first, so the other stays where it is.
        removeAt (sameController > sameControl ? sameController : sameControl);
        if (sameController >= 0 && sameControl >= 0)
            removeAt (sameController > sameControl ? sameControl : sameController);
        items[static_cast<std::size_t> (count++)] = next;
        result.outcome = AddOutcome::added;
        return result;
    }
    bool operator== (const Table& o) const noexcept
    {
        if (count != o.count)
            return false;
        for (int i = 0; i < count; ++i)
            if (! (items[static_cast<std::size_t> (i)] == o.items[static_cast<std::size_t> (i)]))
                return false;
        return true;
    }
    bool operator!= (const Table& o) const noexcept { return ! (*this == o); }
};
static_assert (std::is_trivially_copyable<Table>::value, "must stay plain data");
} // namespace synth::controllers
