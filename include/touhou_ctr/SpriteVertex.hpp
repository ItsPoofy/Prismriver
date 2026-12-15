#pragma once
#include <bit>
#include <cstddef>
#include <cstdint>

namespace TouhouCtr
{
// One 24-byte vertex in PICA's linear arena: float3 position, float2 UV and
// four color bytes. Each game supplies its own vector and color types.
template <class Position, class TexCoord, class Color = std::uint32_t> struct BasicSpriteVertex
{
    Position position;
    TexCoord textureUV;
    Color diffuse;
};

template <class Vertex> constexpr bool IsSpriteVertex()
{
    return sizeof(Vertex) == 24 && offsetof(Vertex, textureUV) == 12 && offsetof(Vertex, diffuse) == 20 &&
           sizeof(Vertex::diffuse) == 4;
}

// Writes an axis-aligned quad in Z order: top-left, top-right, bottom-left, bottom-right.
template <class Vertex>
inline void WriteRectangle(Vertex *out, float left, float right, float top, float bottom, float z, float u0,
                           float v0, float u1, float v1, std::uint32_t color)
{
    static_assert(IsSpriteVertex<Vertex>());
#if defined(__arm__) && !defined(__thumb__)
    // Arrange paired X, Y, U and V values in ascending registers. Each
    // vertex then takes one sequential store to the linear arena.
    register std::uint32_t x0 asm("r0") = std::bit_cast<std::uint32_t>(left);
    register std::uint32_t x1 asm("r1") = std::bit_cast<std::uint32_t>(right);
    register std::uint32_t y0 asm("r2") = std::bit_cast<std::uint32_t>(top);
    register std::uint32_t y1 asm("r3") = std::bit_cast<std::uint32_t>(bottom);
    register std::uint32_t depth asm("r4") = std::bit_cast<std::uint32_t>(z);
    register std::uint32_t uStart asm("r5") = std::bit_cast<std::uint32_t>(u0);
    register std::uint32_t uEnd asm("r6") = std::bit_cast<std::uint32_t>(u1);
    register std::uint32_t vStart asm("r7") = std::bit_cast<std::uint32_t>(v0);
    register std::uint32_t vEnd asm("r8") = std::bit_cast<std::uint32_t>(v1);
    register std::uint32_t diffuse asm("ip") = color;
    asm volatile("stmia %[out]!, {r0,r2,r4,r5,r7,ip}\n\t"
                 "stmia %[out]!, {r1,r2,r4,r6,r7,ip}\n\t"
                 "stmia %[out]!, {r0,r3,r4,r5,r8,ip}\n\t"
                 "stmia %[out]!, {r1,r3,r4,r6,r8,ip}"
                 : [out] "+&r"(out)
                 : "r"(x0), "r"(x1), "r"(y0), "r"(y1), "r"(depth), "r"(uStart), "r"(uEnd), "r"(vStart),
                   "r"(vEnd), "r"(diffuse)
                 : "memory");
#else
    using Color = decltype(Vertex::diffuse);
    const auto packed = std::bit_cast<Color>(color);
    out[0] = {{left, top, z}, {u0, v0}, packed};
    out[1] = {{right, top, z}, {u1, v0}, packed};
    out[2] = {{left, bottom, z}, {u0, v1}, packed};
    out[3] = {{right, bottom, z}, {u1, v1}, packed};
#endif
}

// Swaps the red and blue bytes of a D3D-style ARGB color for PICA's ABGR loader.
constexpr std::uint32_t SwapRedBlue(std::uint32_t color)
{
    return (color & 0xff00ff00u) | ((color & 255) << 16) | ((color >> 16) & 255);
}
} // namespace TouhouCtr
