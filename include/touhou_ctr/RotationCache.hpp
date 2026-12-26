#pragma once
#include <array>
#include <bit>
#include <cstdint>

namespace TouhouCtr
{
// A port supplies its own trigonometry and any precision/mode discriminator.
// Both are part of the exact value being cached; no angle quantization.
template <unsigned Entries = 512> class RotationCache
{
    static_assert(std::has_single_bit(Entries) && Entries > 1);
    struct Entry
    {
        std::uint32_t angle = 0, context = 0;
        float sine = 0, cosine = 1;
        bool valid = false;
    };
    std::array<Entry, Entries> entries{};

public:
    struct Pair { float sine, cosine; };
    template <class Evaluate> Pair Get(float angle, std::uint32_t context, Evaluate evaluate)
    {
        constexpr unsigned Shift = 32 - std::countr_zero(Entries);
        const auto key = std::bit_cast<std::uint32_t>(angle);
        auto &entry = entries[((key ^ (key >> 13)) * 0x9e3779b9u) >> Shift];
        if (!entry.valid || entry.angle != key || entry.context != context)
        {
            const auto result = evaluate(angle);
            entry = {key, context, result.sine, result.cosine, true};
        }
        return {entry.sine, entry.cosine};
    }
};
} // namespace TouhouCtr
