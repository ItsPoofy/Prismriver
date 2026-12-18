#pragma once
#include <3ds.h>
#include <citro3d.h>

namespace TouhouCtr
{
namespace Detail
{
inline C3D_RenderTarget *CreateScreenBuffer(unsigned pixelWidth)
{
    // Composition uses painter order and needs no depth buffer.
    return C3D_RenderTargetCreate(GSP_SCREEN_WIDTH, pixelWidth, GPU_RB_RGBA8, C3D_DEPTHTYPE(-1));
}

inline void LinkScreenBuffer(C3D_RenderTarget *target, gfxScreen_t screen, gfx3dSide_t side)
{
    C3D_RenderTargetSetOutput(target, screen, side,
                              GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
                                  GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |
                                  GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) |
                                  GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
}
} // namespace Detail

inline C3D_RenderTarget *CreateScreenTarget(gfxScreen_t screen)
{
    const int width = screen == GFX_TOP ? (gfxIsWide() ? GSP_SCREEN_HEIGHT_TOP_2X : GSP_SCREEN_HEIGHT_TOP)
                                        : GSP_SCREEN_HEIGHT_BOTTOM;
    C3D_RenderTarget *target = Detail::CreateScreenBuffer(width);
    if (target)
        Detail::LinkScreenBuffer(target, screen, GFX_LEFT);
    return target;
}
} // namespace TouhouCtr
