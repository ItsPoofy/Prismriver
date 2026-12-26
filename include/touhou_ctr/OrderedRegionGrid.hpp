#pragma once

#include <touhou_ctr/ActiveSlots.hpp>
#include <touhou_ctr/CollisionBounds.hpp>

namespace TouhouCtr
{
// Broad phase only: a caller supplies conservative finite bounds and still
// runs its own narrow test. The lowest slot is always visited first. Bins
// at either end extend outside the playfield instead of clipping candidates.
template<unsigned Capacity, unsigned Bands, unsigned Extent>
class OrderedRegionGrid
{
public:
    using Mask = SlotMask<Capacity>;

    void Clear()
    {
        unbounded = {};
        for (auto &row : cells)
            for (auto &cell : row)
                cell = {};
    }

    void IncludeUnbounded(unsigned slot) { unbounded.Include(slot); }

    void Include(unsigned slot, float left, float top, float right, float bottom)
    {
        for (unsigned y = Band(top), lastY = Band(bottom); y <= lastY; ++y)
            for (unsigned x = Band(left), lastX = Band(right); x <= lastX; ++x)
                cells[y][x].Include(slot);
    }

    Mask At(float x, float y) const
    {
        Mask result;
        const auto &cell = cells[Band(y)][Band(x)];
        for (unsigned i = 0; i < Mask::Words; ++i)
            result.bits[i] = cell.bits[i] | unbounded.bits[i];
        return result;
    }

private:
    static unsigned Band(float position) { return CollisionRow<Bands, Extent>(position); }
    Mask cells[Bands][Bands]{}, unbounded{};
};
} // namespace TouhouCtr
