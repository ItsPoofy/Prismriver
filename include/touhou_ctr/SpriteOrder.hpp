#pragma once
#include <cstdint>

namespace TouhouCtr
{
// Submit at most Capacity sprites with zero-based group and texture keys.
// Visit once after submission. Equal keys retain their original order.
template <unsigned Capacity, unsigned Groups, unsigned Textures> class SpriteOrder
{
    using Index = std::uint16_t;
    static_assert(Capacity <= 65535 && Groups <= 65536 && Textures <= 65536);
    struct Entry
    {
        Index slot;
        Index group;
    };
    Entry active[Capacity];
    Entry byTexture[Capacity];
    Index scratch[Capacity]; // Texture keys until the texture pass; then final slot indices.
    Index groups[Groups]{};
    unsigned count = 0;
    bool singleTexture = true;

    static void CountsToOffsets(auto &counts)
    {
        Index start = 0;
        for (auto &size : counts)
        {
            const Index next = start + size;
            size = start;
            start = next;
        }
    }

  public:
    void Add(Index slot, Index group, Index texture)
    {
        active[count] = {slot, group};
        scratch[count++] = texture;
        singleTexture &= texture == scratch[0];
        ++groups[group];
    }

    template <class Draw> void Visit(Draw draw)
    {
        if (!count)
            return;
        const Entry *entries = active;
        if (!singleTexture)
        {
            Index textures[Textures]{};
            for (unsigned i = 0; i < count; ++i)
                ++textures[scratch[i]];
            CountsToOffsets(textures);
            for (unsigned i = 0; i < count; ++i)
                byTexture[textures[scratch[i]]++] = active[i];
            entries = byTexture;
        }
        if (groups[entries[0].group] == count)
        {
            for (unsigned i = 0; i < count; ++i)
                draw(entries[i].slot);
            return;
        }
        // The offsets consume group counts. Reuse texture-key storage for final slot indices.
        CountsToOffsets(groups);
        for (unsigned i = 0; i < count; ++i)
            scratch[groups[entries[i].group]++] = entries[i].slot;
        for (unsigned i = 0; i < count; ++i)
            draw(scratch[i]);
    }
};
} // namespace TouhouCtr
