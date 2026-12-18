#pragma once

#include <cstddef>
#include <cstring>
#include <type_traits>

namespace TouhouCtr
{
// Preserve the games' multiply-then-divide rounding for each row of a volley.
inline float BulletRowSpeed(float first, float last, int row, int rows)
{
    return first - (first - last) * float(row) / float(rows);
}

template <std::size_t Bytes>
inline void CopyAnimationWords(unsigned char *output, const unsigned char *input)
{
#if defined(__3DS__) && defined(__arm__) && !defined(__thumb__)
    // ARM11 can transfer eight aligned words per instruction.
    constexpr std::size_t chunk = 32;
    for (std::size_t i = 0; i < Bytes / chunk; ++i)
    {
        asm volatile("ldmia %0!, {r2-r8, ip}\n\t"
                     "stmia %1!, {r2-r8, ip}"
                     : "+&r"(input), "+&r"(output)
                     :
                     : "r2", "r3", "r4", "r5", "r6", "r7", "r8", "ip", "memory");
    }
    std::memcpy(output, input, Bytes % chunk);
#else
    std::memcpy(output, input, Bytes);
#endif
}

// Sprite-only paths never consume the transform matrices. The game supplies
// their layout and decides whether the current renderer can omit them.
template <std::size_t MatrixStart, std::size_t MatrixEnd, class Vm>
inline void CopySpriteAnimation(Vm &destination, const Vm &source)
{
    static_assert(std::is_trivially_copyable_v<Vm> && alignof(Vm) >= 4);
    static_assert(MatrixStart <= MatrixEnd && MatrixEnd <= sizeof(Vm) && MatrixEnd % 4 == 0);
    auto *out = reinterpret_cast<unsigned char *>(&destination);
    const auto *in = reinterpret_cast<const unsigned char *>(&source);
    CopyAnimationWords<MatrixStart>(out, in);
    CopyAnimationWords<sizeof(Vm) - MatrixEnd>(out + MatrixEnd, in + MatrixEnd);
}
} // namespace TouhouCtr
