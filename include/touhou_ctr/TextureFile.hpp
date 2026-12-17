#pragma once
#include <citro3d.h>
#include <cstdio>
#include <memory>

namespace TouhouCtr
{
// TXN2 texture file: this header, then texel data already in PICA's tiled layout.
struct TextureFileHeader
{
    u32 magic;
    u32 width;
    u32 height;
    u32 paddedWidth;
    u32 paddedHeight;
    u32 format;
    u32 maxLevel;
};
static_assert(sizeof(TextureFileHeader) == 28);
constexpr u32 TextureFileMagic = 0x324e5854; // TXN2

// Returns 0 for formats the TXN2 files do not use.
constexpr unsigned BytesPerPixel(GPU_TEXCOLOR format)
{
    switch (format)
    {
    case GPU_RGBA8:
        return 4;
    case GPU_RGB8:
        return 3;
    case GPU_RGBA5551:
    case GPU_RGB565:
    case GPU_RGBA4:
        return 2;
    default:
        return 0;
    }
}

// Loads level zero of a TXN2 file into a new linear texture with linear
// filtering and edge clamping. width and height receive the image size inside
// the padded texture. On failure, texture is left uninitialized.
inline bool LoadTextureFile(const char *path, C3D_Tex &texture, u32 &width, u32 &height)
{
    using File = std::unique_ptr<FILE, decltype(&fclose)>;
    File file(fopen(path, "rb"), fclose);
    if (!file)
        return false;
    TextureFileHeader header{};
    if (fread(&header, sizeof(header), 1, file.get()) != 1 || header.magic != TextureFileMagic)
        return false;
    const auto validSize = [](u32 size) { return size >= 8 && size <= 1024 && !(size & (size - 1)); };
    if (!validSize(header.paddedWidth) || !validSize(header.paddedHeight) || !header.width || !header.height ||
        header.width > header.paddedWidth || header.height > header.paddedHeight || header.format > GPU_RGBA4 ||
        header.maxLevel > u32(C3D_TexCalcMaxLevel(header.paddedWidth, header.paddedHeight)))
        return false;
    const auto format = static_cast<GPU_TEXCOLOR>(header.format);
    const u32 baseSize = header.paddedWidth * header.paddedHeight * BytesPerPixel(format);
    const u32 bytes = C3D_TexCalcTotalSize(baseSize, header.maxLevel);
    if (fseek(file.get(), 0, SEEK_END) || ftell(file.get()) != long(sizeof(header) + bytes) ||
        fseek(file.get(), sizeof(header), SEEK_SET))
        return false;
    // Older packs may contain mip tails. Only level zero is uploaded.
    const C3D_TexInitParams params{u16(header.paddedWidth), u16(header.paddedHeight), 0, format, GPU_TEX_2D, false};
    if (!C3D_TexInitWithParams(&texture, nullptr, params))
        return false;
    if (fread(texture.data, 1, baseSize, file.get()) != baseSize)
    {
        C3D_TexDelete(&texture);
        texture = {};
        return false;
    }
    C3D_TexSetFilter(&texture, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&texture, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_TexFlush(&texture);
    width = header.width;
    height = header.height;
    return true;
}
} // namespace TouhouCtr
