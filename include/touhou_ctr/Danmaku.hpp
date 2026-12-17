#pragma once
#include <touhou_ctr/SpriteVertex.hpp>

namespace TouhouCtr
{
// Retain edge-touching quads and reject only a common outside plane.
template <class View, class Point>
inline bool OutsideViewport(const View &view, const Point &a, const Point &b, const Point &c, const Point &d)
{
    const float right = view.x + view.width;
    const float bottom = view.y + view.height;
    return (a.x < view.x && b.x < view.x && c.x < view.x && d.x < view.x) ||
           (a.y < view.y && b.y < view.y && c.y < view.y && d.y < view.y) ||
           (a.x > right && b.x > right && c.x > right && d.x > right) ||
           (a.y > bottom && b.y > bottom && c.y > bottom && d.y > bottom);
}

// Collect adjacent compatible sprites without sorting across draw barriers.
// The adapter supplies a stable key and decides which materials may share it.
template <class Key, class Entry, unsigned Capacity> class OrderedSpriteRun
{
    static_assert(Capacity > 0);
    Key first{};
    Entry entries[Capacity];
    unsigned count = 0;

  public:
    template <class Draw> void Flush(Draw draw)
    {
        if (count)
            draw(first, entries, count);
        count = 0;
    }

    template <class Compatible, class Draw>
    void Append(Key key, const Entry &entry, Compatible compatible, Draw draw)
    {
        if (count && !compatible(first, key))
            Flush(draw);
        if (!count)
            first = key;
        entries[count++] = entry;
        if (count == Capacity)
            Flush(draw);
    }
};

// Geometry after game-specific interpolation and pixel alignment. Material
// changes delimit runs, so commands need no game pointers or texture handles.
struct DanmakuQuad
{
    struct Point { float x, y; };
    Point tl, tr, bl, br;
    float z, u0, v0, u1, v1;
    std::uint32_t color;

    template <class Vertex> void Write(Vertex *out) const
    {
        static_assert(IsSpriteVertex<Vertex>());
        const auto tint = std::bit_cast<decltype(Vertex::diffuse)>(color);
        out[0] = {{tl.x, tl.y, z}, {u0, v0}, tint};
        out[1] = {{tr.x, tr.y, z}, {u1, v0}, tint};
        out[2] = {{bl.x, bl.y, z}, {u0, v1}, tint};
        out[3] = {{br.x, br.y, z}, {u1, v1}, tint};
    }
};

// A run owns the next contiguous range until the caller commits its
// written prefix. No other arena allocation may intervene.
template <class Vertex> struct DanmakuRun
{
    Vertex *first = nullptr;
    unsigned capacity = 0;
    unsigned written = 0;

    Vertex *Next()
    {
        if (written == capacity)
            return nullptr;
        return first + 4 * written++;
    }
};

// Known-size runs reserve once. If space is tight, retain the visible prefix.
template <class Reserve, class Emit>
inline void SubmitDanmaku(unsigned count, Reserve reserve, Emit emit)
{
    if (!count)
        return;
    auto *vertices = reserve(count);
    DanmakuRun run{vertices, vertices ? count : 0u, 0u};
    for (unsigned i = 0; i < count; ++i)
    {
        auto *out = vertices ? run.Next() : reserve(1);
        if (!out)
            break;
        emit(i, out);
    }
}
} // namespace TouhouCtr
