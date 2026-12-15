#pragma once
#include <algorithm>
#include <cmath>

namespace TouhouCtr
{
inline int Pixel(float coordinate, float scale)
{
    return int(std::lround(coordinate * scale));
}

// A logical viewport axis scaled onto whole framebuffer pixels. clipScale and
// clipOffset fold the rounding back into clip space so geometry keeps its
// fractional placement: x' = x * clipScale + w * clipOffset.
struct Axis
{
    int origin, extent;
    float clipScale, clipOffset;
};

inline Axis RasterizeAxis(int origin, int extent, float scale, int minimumExtent = 0)
{
    const int rasterOrigin = Pixel(origin, scale);
    const int rasterExtent = std::max(minimumExtent, Pixel(extent, scale));
    const float clipScale = extent * scale / rasterExtent;
    const float clipOffset = 2 * (origin * scale - rasterOrigin) / rasterExtent + clipScale - 1;
    return {rasterOrigin, rasterExtent, clipScale, clipOffset};
}
} // namespace TouhouCtr
