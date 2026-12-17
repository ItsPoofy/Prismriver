#pragma once
#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace TouhouCtr
{
// Fixed layers, with ascending pool order inside a layer. Ports with dynamic
// texture order must resolve that order before submitting their sprites.
template <std::size_t Capacity, unsigned Layers> class LayeredSlots
{
    static_assert(Capacity > 0 && Capacity <= 2048 && Layers > 0);
    static constexpr unsigned Words = (Capacity + 31) / 32;
    using Mask = std::conditional_t<(Words <= 32), std::uint32_t, std::uint64_t>;
    Mask occupiedWords[Layers]{};
    std::uint32_t layers[Layers][Words]{};

  public:
    void Add(int group, unsigned index)
    {
        if (static_cast<unsigned>(group) < Layers && index < Capacity)
        {
            layers[group][index / 32] |= 1u << (index % 32);
            occupiedWords[group] |= Mask{1} << (index / 32);
        }
    }

    void Remove(int group, unsigned index)
    {
        if (static_cast<unsigned>(group) < Layers && index < Capacity)
        {
            auto &bits = layers[group][index / 32];
            bits &= ~(1u << (index % 32));
            if (!bits)
                occupiedWords[group] &= ~(Mask{1} << (index / 32));
        }
    }

    template <class Draw> void Each(Draw draw) const
    {
        for (unsigned group = 0; group < Layers; ++group)
        {
            for (auto words = occupiedWords[group]; words; words &= words - 1)
            {
                const unsigned word = std::countr_zero(words);
                auto bits = layers[group][word];
                while (bits)
                {
                    draw(word * 32 + std::countr_zero(bits));
                    bits &= bits - 1;
                }
            }
        }
    }
};
}
