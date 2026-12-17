#pragma once
#include <3ds.h>
#include <citro3d.h>

namespace TouhouCtr
{
// Screen composition uses painter order and needs no depth buffer.
inline C3D_RenderTarget *CreateScreenTarget(gfxScreen_t screen)
{
    const int height = screen == GFX_TOP ? (gfxIsWide() ? GSP_SCREEN_HEIGHT_TOP_2X : GSP_SCREEN_HEIGHT_TOP)
                                         : GSP_SCREEN_HEIGHT_BOTTOM;
    C3D_RenderTarget *target = C3D_RenderTargetCreate(GSP_SCREEN_WIDTH, height, GPU_RB_RGBA8, C3D_DEPTHTYPE(-1));
    if (target)
        C3D_RenderTargetSetOutput(target, screen, GFX_LEFT,
                                  GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
                                      GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |
                                      GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) |
                                      GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
    return target;
}
} // namespace TouhouCtr
