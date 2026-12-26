#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>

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
    // Even an unaligned rectangle often covers whole 8-texel tiles. Only
    // the partial tiles at its two ends need per-pixel Morton offsets.
    const unsigned lead = std::min(width, (8u - (x & 7u)) & 7u);
    const unsigned interior = (width - lead) & ~7u;
    const unsigned tail = lead + interior;
    auto *texels = static_cast<std::uint32_t *>(texture.data);
    for (unsigned row = 0; row < height; row++)
    {
        const auto *source = rgba + row * width * 4;
        const auto writeEdge = [&](unsigned first, unsigned last)
        {
            for (unsigned column = first; column < last; column++)
            {
                std::uint32_t pixel;
                std::memcpy(&pixel, source + column * 4, sizeof(pixel));
                texels[TexelOffset(x + column, y + row, texture.width)] = __builtin_bswap32(pixel);
            }
        };
        writeEdge(0, lead);
        if (interior)
            WriteRgbaTileRow(texels + TexelOffset(x + lead, y + row, texture.width),
                             source + lead * 4, interior);
        writeEdge(tail, width);
    }
    FlushRgba8Rows(texture, y, height);
}


// Writes CPU-generated pixels directly into a level-zero PICA sheet. The
// encoder maps one source pixel to the texture's native word. Pad a partial
// image with zeroes; the caller flushes the updated texture before sampling.
template <class Pixel, class Encode>
bool WriteTiledImage(C3D_Tex &texture, unsigned width, unsigned height,
                     std::span<const std::uint8_t> source, Encode encode)
{
    static_assert(sizeof(Pixel) == 2 || sizeof(Pixel) == 4);
    const unsigned pitch = texture.width;
    if (!texture.data || C3D_TexGetType(&texture) != GPU_TEX_2D || texture.maxLevel ||
        pitch > 1024 || texture.height > 1024 || !width || !height || width > pitch || height > texture.height ||
        (pitch & 7) || (texture.height & 7) || texture.size != pitch * texture.height * sizeof(Pixel) ||
        source.size() != width * height * sizeof(Pixel))
        return false;

    auto *destination = static_cast<Pixel *>(texture.data);
    if (width != pitch || height != texture.height)
        std::memset(destination, 0, texture.size);

    constexpr unsigned MortonX[]{0, 1, 4, 5, 16, 17, 20, 21};
    for (unsigned tileY = 0; tileY < height; tileY += 8)
    {
        auto *tileRow = destination + tileY * pitch;
        const auto *sourceRow = source.data() + tileY * width * sizeof(Pixel);
        const unsigned rows = std::min(8u, height - tileY);
        for (unsigned tileX = 0; tileX < width; tileX += 8)
        {
            auto *tile = tileRow + tileX * 8;
            const unsigned columns = std::min(8u, width - tileX);
            for (unsigned row = 0; row < rows; row++)
            {
                const auto *pixels = sourceRow + (row * width + tileX) * sizeof(Pixel);
                auto *output = tile + MortonX[row] * 2;
                for (unsigned column = 0; column < columns; column++)
                {
                    Pixel pixel;
                    std::memcpy(&pixel, pixels + column * sizeof(Pixel), sizeof(Pixel));
                    output[MortonX[column]] = encode(pixel);
                }
            }
        }
    }
    return true;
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
