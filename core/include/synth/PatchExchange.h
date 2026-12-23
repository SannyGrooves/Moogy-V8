#pragma once
// Lock-free patch handoff (D014) for exactly ONE writer thread and ONE reader thread.
// Three fixed slots: one owned by the writer, one by the reader, one in between.
// A slot is only rewritten after the reader has given it back. No locks, no allocation.
#include "synth/Patch.h"

#include <atomic>

namespace synth
{
template <typename Value>
class TripleBuffer
{
public:
    // Writer thread: fill writeSlot(), then publish().
    Value& writeSlot() noexcept { return slot[writer]; }

    void publish() noexcept
    {
        writer = middle.exchange (writer | fresh, std::memory_order_acq_rel) & indexMask;
    }

    // Reader thread: returns true if readSlot() now holds a newer value.
    bool update() noexcept
    {
        if ((middle.load (std::memory_order_relaxed) & fresh) == 0u)
            return false;
        reader = middle.exchange (reader, std::memory_order_acq_rel) & indexMask;
        return true;
    }

    const Value& readSlot() const noexcept { return slot[reader]; }

private:
    static constexpr unsigned fresh = 4u, indexMask = 3u;
    static_assert (std::atomic<unsigned>::is_always_lock_free, "atomic must be lock-free");

    Value slot[3] {};
    std::atomic<unsigned> middle { 1u };
    unsigned writer = 0u, reader = 2u;
};

using PatchExchange = TripleBuffer<Patch>;
} // namespace synth
