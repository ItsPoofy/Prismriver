#pragma once
#include <citro3d.h>
#include <tex3ds.h>
#include <algorithm>

namespace TouhouCtr
{
struct ScreenImage
{
    C3D_Tex *tex;
    const Tex3DS_SubTexture *subtex;
};

constexpr u32 Rgba(u8 r, u8 g, u8 b, u8 a)
{
    return r | (u32(g) << 8) | (u32(b) << 16) | (u32(a) << 24);
}

struct Tint
{
    u32 color = 0xffffffff;
    u8 strength = 255;

    static Tint Opacity(float alpha)
    {
        return {Rgba(255, 255, 255, u8(std::clamp(alpha, 0.f, 1.f) * 255))};
    }
};
} // namespace TouhouCtr
