#pragma once
#include <span>

namespace TouhouCtr
{
// Pack static instances into one contiguous array. Stable scatter preserves
// file order for translucent layers. The caller owns the destination storage.
template <unsigned Layers> struct StageLayers
{
    unsigned offsets[Layers + 1]{};

    template <class Entry, class Layer, class Build>
    void Prepare(Entry *destination, unsigned count, Layer layerOf, Build build)
    {
        for (auto &offset : offsets)
            offset = 0;
        for (unsigned i = 0; i < count; ++i)
        {
            const unsigned layer = layerOf(i);
            if (layer < Layers)
                ++offsets[layer + 1];
        }
        unsigned cursor[Layers];
        for (unsigned layer = 0; layer < Layers; ++layer)
        {
            cursor[layer] = offsets[layer];
            offsets[layer + 1] += offsets[layer];
        }
        for (unsigned i = 0; i < count; ++i)
        {
            const unsigned layer = layerOf(i);
            if (layer < Layers)
                destination[cursor[layer]++] = build(i);
        }
    }

    template <class Entry> std::span<const Entry> Instances(const Entry *entries, unsigned layer) const
    {
        if (layer >= Layers || offsets[layer] == offsets[layer + 1])
            return {};
        return {entries + offsets[layer], offsets[layer + 1] - offsets[layer]};
    }
};
} // namespace TouhouCtr
