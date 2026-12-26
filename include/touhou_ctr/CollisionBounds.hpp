#pragma once
#include <bit>
#include <cstdint>

namespace TouhouCtr
{
struct GrazeAxis
{
    float low, high;

    GrazeAxis(float center, float size)
        : low(center - size * 0.5f - 20.f), high(center + size * 0.5f + 20.f)
    {
    }

    bool Outside(float minimum, float maximum) const
    {
        return minimum > high || maximum < low;
    }
};

// Clamp offscreen queries to the outer bands so projectiles crossing
// the playfield boundary can still collide.
template <unsigned Bands, unsigned Height> constexpr unsigned CollisionRow(float y)
{
    static_assert(Bands && Height);
    if (!(y > 0.f))
        return 0;
    if (y >= (Bands - 1) * Height)
        return Bands - 1;
    return unsigned(y) / Height;
}

template <unsigned Capacity, unsigned Bands, unsigned Height, unsigned Threshold>
struct RectangleBands
{
    static_assert(Capacity > 0 && Capacity <= 32 && Threshold > 0);
    struct Rect
    {
        float left, top, right, bottom;
    };
    Rect active[Capacity];
    unsigned count;
    unsigned rows[Bands];

    void Index()
    {
        if (count < Threshold)
            return;
        for (auto &row : rows)
            row = 0;
        for (unsigned i = 0; i < count; ++i)
        {
            const unsigned last = CollisionRow<Bands, Height>(active[i].bottom);
            for (unsigned row = CollisionRow<Bands, Height>(active[i].top); row <= last; ++row)
                rows[row] |= 1u << i;
        }
    }

    bool Intersects(float left, float top, float right, float bottom) const
    {
        auto overlaps = [&](const Rect &candidate) {
            return !(candidate.left > right || candidate.right < left || candidate.top > bottom || candidate.bottom < top);
        };
        if (count < Threshold)
        {
            for (unsigned i = 0; i < count; ++i)
                if (overlaps(active[i]))
                    return true;
            return false;
        }
        const unsigned last = CollisionRow<Bands, Height>(bottom);
        unsigned candidates = 0;
        for (unsigned row = CollisionRow<Bands, Height>(top); row <= last; ++row)
            candidates |= rows[row];
        while (candidates)
        {
            if (overlaps(active[std::countr_zero(candidates)]))
                return true;
            candidates &= candidates - 1;
        }
        return false;
    }
};

// Keep candidates in insertion order so a query returns the first overlapping
// circle. The first and last bands also cover points outside the playfield.
template <unsigned Capacity, unsigned Bands, unsigned Height> struct CircleBands
{
    static_assert(Capacity <= 255 && Bands && Height);
    struct Band
    {
        std::uint8_t count;
        std::uint8_t indices[Capacity];
    };
    Band rows[Bands];

    void Clear()
    {
        for (auto &row : rows)
            row.count = 0;
    }

    void Add(unsigned index, float y, float radiusSquared)
    {
        for (unsigned i = 0; i < Bands; ++i)
        {
            const float low = float(i * Height);
            const float high = low + Height;
            // Use the narrow test's arithmetic, including its strict boundary.
            const float dy = i && y < low ? low - y : i + 1 < Bands && y > high ? high - y : 0;
            if (dy * dy < radiusSquared)
                rows[i].indices[rows[i].count++] = index;
        }
    }

    const Band &At(float y) const
    {
        return rows[CollisionRow<Bands, Height>(y)];
    }
};
} // namespace TouhouCtr
