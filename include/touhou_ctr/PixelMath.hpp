#pragma once
#include <bit>
#include <cmath>
#include <cstdint>

// newlib declares sincosf only for _GNU_SOURCE builds.
extern "C" void sincosf(float, float *, float *);

// Exact replacements for per-sprite libm calls. Each function returns the same
// bits as the expression it documents, assuming the FPU's default
// round-to-nearest mode and no -ffast-math.
namespace TouhouCtr
{
// rintf(value): round half to even. Binary32 has unit spacing from 2^23 to
// 2^24, so shifting the magnitude into that interval rounds it in hardware.
inline float RoundPixel(float value)
{
    constexpr float bias = 0x1p23f;
    // Most screen coordinates are positive. A single unsigned comparison
    // excludes negatives (including -0), large magnitudes and nonfinite values.
    if (std::bit_cast<std::uint32_t>(value) < std::bit_cast<std::uint32_t>(bias))
        return (value + bias) - bias;
    if (std::abs(value) >= bias)
        return value;
    const float shift = std::copysign(bias, value);
    return std::copysign((value + shift) - shift, value);
}

// floorf(value + 0.5f), the D3D-era pixel snap.
inline float RoundHalfUp(float value)
{
    const float shifted = value + 0.5f;
    // Positive screen coordinates truncate directly on ARM11. The unsigned
    // test excludes negative zero, nonfinite values and signed overflow.
    if (std::bit_cast<std::uint32_t>(shifted) < std::bit_cast<std::uint32_t>(0x1p31f))
        return static_cast<float>(static_cast<std::int32_t>(shifted));

    // 1.5 * 2^23 keeps every |x| < 2^22 inside the unit-spacing interval.
    constexpr float bias = 0x1.8p23f;
    if (!(std::abs(shifted) < 0x1p22f) || shifted == 0)
        return std::floor(shifted);
    const float nearest = (shifted + bias) - bias;
    return nearest > shifted ? nearest - 1 : nearest;
}

// Snaps game coordinates drawn at a scale, where framebuffer pixel = game
// coordinate * scale. Snapping on the game's 640x480 grid before scaling makes a
// moving sprite step unevenly and alternate between two on-screen widths.
template <float (*Round)(float)> struct PixelGrid
{
    float scale, inverse;
    bool Unit() const { return scale == 1; }
    float Point(float value) const { return Round(value * scale) * inverse; }
    // A span from low with a fixed whole-pixel extent.
    void Span(float low, float extent, float &start, float &end) const
    {
        const float first = Round(low * scale);
        start = first * inverse;
        end = (first + Round(extent * scale)) * inverse;
    }
};

struct Rotation
{
    std::uint32_t key;
    float sine;
    float cosine;
};

// sinf and cosf of angle. newlib's sincosf runs the same polynomials after a
// single range reduction, matching both calls for every binary32 input.
inline Rotation SinCos(float angle)
{
    Rotation result{std::bit_cast<std::uint32_t>(angle), 0, 0};
    ::sincosf(angle, &result.sine, &result.cosine);
    return result;
}

// SinCos with results cached by the angle's exact bits, for headings that
// recur across frames.
inline Rotation RotationFor(float angle)
{
    static Rotation cache[1024]{};
    const std::uint32_t key = std::bit_cast<std::uint32_t>(angle);
    if ((key << 1) == 0)
        return {key, angle, 1.f};
    auto &entry = cache[(key * 0x9e3779b9u) >> 22];
    if (entry.key != key)
        entry = SinCos(angle);
    return entry;
}
} // namespace TouhouCtr
