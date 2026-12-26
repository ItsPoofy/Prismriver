#pragma once
#include <algorithm>
#include <bit>
#include <citro3d.h>

namespace TouhouCtr
{
// Owns a texture-backed render target with a separate logical extent. The
// padded part of its texture is not part of the image. Destroy after the last
// GPU use completes and before C3D_Fini.
class OffscreenSurface
{
    C3D_Tex texture{};
    C3D_RenderTarget *target = nullptr;
    unsigned width = 0, height = 0;

  public:
    OffscreenSurface() = default;
    OffscreenSurface(const OffscreenSurface &) = delete;
    OffscreenSurface &operator=(const OffscreenSurface &) = delete;
    ~OffscreenSurface() { Shutdown(); }

    bool Initialize(unsigned imageWidth, unsigned imageHeight, C3D_DEPTHTYPE depth = C3D_DEPTHTYPE(-1), unsigned minimumWidth = 8)
    {
        constexpr unsigned MinTextureSize = 8;
        constexpr unsigned MaxTextureSize = 1024;
        if (target || !imageWidth || !imageHeight || imageWidth > MaxTextureSize || imageHeight > MaxTextureSize)
            return false;

        const auto storageWidth = std::bit_ceil(std::max({MinTextureSize, minimumWidth, imageWidth}));
        const auto storageHeight = std::bit_ceil(imageHeight < MinTextureSize ? MinTextureSize : imageHeight);
        if (!C3D_TexInitVRAM(&texture, storageWidth, storageHeight, GPU_RGBA8))
            return false;
        target = C3D_RenderTargetCreateFromTex(&texture, GPU_TEXFACE_2D, 0, depth);
        if (!target)
        {
            C3D_TexDelete(&texture);
            texture = {};
            return false;
        }
        width = imageWidth;
        height = imageHeight;
        return true;
    }

    void Shutdown()
    {
        if (!target)
            return;
        C3D_RenderTargetDelete(target);
        C3D_TexDelete(&texture);
        target = nullptr;
        texture = {};
        width = height = 0;
    }

    C3D_RenderTarget *Target() const { return target; }
    C3D_Tex &Texture() { return texture; }
    unsigned Width() const { return width; }
    unsigned Height() const { return height; }
};
} // namespace TouhouCtr
