#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace TouhouCtr
{
// Texel index in PICA's 8x8 Morton-tiled layout.
constexpr std::uint32_t TexelOffset(std::uint32_t x, std::uint32_t y, std::uint32_t width)
{
    std::uint32_t morton = 0;
    for (std::uint32_t bit = 0; bit < 3; bit++)
        morton |= ((x >> bit) & 1) << (2 * bit) | ((y >> bit) & 1) << (2 * bit + 1);
    return ((y >> 3) * (width >> 3) + (x >> 3)) * 64 + morton;
}

// Writes one row of RGBA bytes into an RGBA8 texture. destination already
// includes the row's Y bits. width must be a multiple of eight.
inline void WriteRgbaTileRow(std::uint32_t *destination, const std::uint8_t *rgba, unsigned width)
{
    for (unsigned x = 0; x < width; x += 8)
    {
        for (unsigned column = 0; column < 8; column++)
        {
            std::uint32_t pixel;
            std::memcpy(&pixel, rgba + (x + column) * 4, sizeof(pixel));
            destination[x * 8 + TexelOffset(column, 0, 8)] = __builtin_bswap32(pixel);
        }
    }
}

// Morton tiles interleave eight rows. Flush only bands touched by the upload.
inline void FlushTextureRows(const C3D_Tex &texture, unsigned y, unsigned height, unsigned bytesPerPixel)
{
    if (!height || y >= texture.height)
        return;
    const unsigned first = y & ~7u;
    const unsigned end = (y + std::min(height, unsigned(texture.height) - y) + 7) & ~7u;
    const unsigned stride = texture.width * bytesPerPixel;
    auto *data = static_cast<std::uint8_t *>(texture.data);
    GSPGPU_FlushDataCache(data + first * stride, (end - first) * stride);
}

inline void FlushRgba8Rows(const C3D_Tex &texture, unsigned y, unsigned height)
{
    FlushTextureRows(texture, y, height, 4);
}

// Writes a rectangle of RGBA bytes into an RGBA8 texture and flushes its rows.
inline void WriteRgba8Rect(C3D_Tex &texture, unsigned x, unsigned y, unsigned width, unsigned height,
                           const std::uint8_t *rgba)
{
    auto *texels = static_cast<std::uint32_t *>(texture.data);
    for (unsigned row = 0; row < height; row++)
    {
        const auto *source = rgba + row * width * 4;
        if ((x | width) % 8 == 0)
        {
            WriteRgbaTileRow(texels + TexelOffset(x, y + row, texture.width), source, width);
            continue;
        }
        for (unsigned column = 0; column < width; column++)
        {
            std::uint32_t pixel;
            std::memcpy(&pixel, source + column * 4, sizeof(pixel));
            texels[TexelOffset(x + column, y + row, texture.width)] = __builtin_bswap32(pixel);
        }
    }
    FlushRgba8Rows(texture, y, height);
}

// An RGBA8 texel holds A, B, G and R in ascending addresses. Returns the
// pixel with R, G, B and A in ascending addresses.
constexpr std::uint32_t TexelToRgba(std::uint32_t texel)
{
    return __builtin_bswap32(texel);
}

// Draws a premultiplied overlay texel over an RGBA pixel, matching the
// display composition of the gameplay UI layer. The result is opaque.
inline std::uint32_t CompositeOverlay(std::uint32_t rgba, std::uint32_t overlayTexel)
{
    std::uint8_t channels[4];
    std::memcpy(channels, &rgba, sizeof(channels));
    const unsigned inverseAlpha = 255 - (overlayTexel & 255);
    for (unsigned channel = 0; channel < 3; channel++)
    {
        const unsigned overlay = (overlayTexel >> (24 - channel * 8)) & 255;
        channels[channel] = std::min(255u, overlay + (channels[channel] * inverseAlpha + 127) / 255);
    }
    channels[3] = 255;
    std::memcpy(&rgba, channels, sizeof(rgba));
    return rgba;
}
} // namespace TouhouCtr
