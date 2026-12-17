#pragma once

#include <bit>
#include <cstdint>
#include <iterator>

namespace TouhouCtr
{
// The pools allocate circularly, but update and draw in slot order. Keep
// holes inside the range so wrapping never changes that order.
struct ActiveRange
{
    unsigned first = 0;
    unsigned end = 0;

    void Include(unsigned index)
    {
        if (!end || index < first)
            first = index;
        if (index >= end)
            end = index + 1;
    }

    template <class Active> void Trim(Active active)
    {
        while (end > first && !active(end - 1))
            --end;
        while (first < end && !active(first))
            ++first;
        if (first == end)
            first = end = 0;
    }
};

// Marks slots that may be live, for pools whose live slots are scattered.
// Spawning marks a slot and a scan that finds it free unmarks it, so loops
// still check each visited slot.
template <unsigned Count> struct SlotMask
{
    static constexpr unsigned Words = (Count + 31) / 32;
    std::uint32_t bits[Words] = {};

    void Include(unsigned index)
    {
        bits[index / 32] |= 1u << (index % 32);
    }
    void Exclude(unsigned index)
    {
        bits[index / 32] &= ~(1u << (index % 32));
    }
    // Search in circular allocation order. Ignore padding in the final word.
    template <unsigned Limit = Count> unsigned NextFree(unsigned start) const
    {
        static_assert(Limit > 0 && Limit <= Count);
        constexpr unsigned words = (Limit + 31) / 32;
        const unsigned first = start / 32;
        for (unsigned step = 0; step <= words; ++step)
        {
            unsigned word = first + step;
            if (word >= words)
                word -= words;
            std::uint32_t freeBits = ~bits[word];
            if (!step)
                freeBits &= ~0u << (start % 32);
            if (freeBits)
            {
                const unsigned slot = word * 32 + std::countr_zero(freeBits);
                if (slot < Limit)
                    return slot;
            }
        }
        return Limit;
    }

    // Advance the circular cursor only when a slot was claimed.
    template <unsigned Limit = Count> unsigned Acquire(unsigned &cursor)
    {
        const unsigned index = NextFree<Limit>(cursor);
        if (index != Limit)
        {
            Include(index);
            cursor = index + 1 == Limit ? 0 : index + 1;
        }
        return index;
    }

    // Visit each slot at most once, even if initialization releases it.
    // A partial burst keeps its spawned effects and restores the cursor.
    // Limit excludes reserved slots and the overflow sentinel.
    template <unsigned Limit, class Spawn>
    unsigned SpawnBurst(unsigned &cursor, int requested, Spawn spawn)
    {
        static_assert(Limit < Count, "The last slot must be reserved for overflow");
        const unsigned start = cursor;
        unsigned remaining = Limit;
        while (remaining)
        {
            const bool occupied = bits[cursor / 32] & (1u << (cursor % 32));
            const unsigned index = occupied ? NextFree<Limit>(cursor) : cursor;
            if (index == Limit)
                break;
            const unsigned distance = index >= cursor ? index - cursor : Limit + index - cursor;
            if (distance >= remaining)
                break;
            remaining -= distance + 1;
            cursor = index + 1 == Limit ? 0 : index + 1;
            Include(index);
            spawn(index);
            if (--requested == 0)
                return index;
        }
        cursor = start;
        return Count - 1;
    }

    // Snapshot one word at a time. The visitor may release the current slot.
    // For scripts that can spawn later in the same word use Next(index).
    class Cursor
    {
        const SlotMask &mask;
        unsigned word = 0;
        std::uint32_t remaining;

      public:
        explicit Cursor(const SlotMask &slots) : mask(slots), remaining(slots.bits[0]) {}

        unsigned Next()
        {
            while (!remaining)
            {
                if (++word >= Words)
                    return Count;
                remaining = mask.bits[word];
            }
            const unsigned index = word * 32 + std::countr_zero(remaining);
            remaining &= remaining - 1;
            return index;
        }
    };

    // The first marked slot at or after index, or Count. Loops call this after
    // each visit, so slots marked further on during a loop are still visited.
    unsigned Next(unsigned index) const
    {
        unsigned word = index / 32;
        if (word >= Words)
            return Count;
        if (const std::uint32_t pending = bits[word] >> (index % 32))
            return index + std::countr_zero(pending);
        while (++word < Words)
            if (bits[word])
                return word * 32 + std::countr_zero(bits[word]);
        return Count;
    }
};
} // namespace TouhouCtr
