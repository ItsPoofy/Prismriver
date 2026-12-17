#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <touhou_ctr/Log.hpp>
#include <cstdint>
#include <touhou_ctr/FrameLifecycle.hpp>

namespace TouhouCtr
{
inline bool InVram(const void *data)
{
    const auto address = reinterpret_cast<std::uintptr_t>(data);
    return address >= OS_VRAM_VADDR && address < OS_VRAM_VADDR + OS_VRAM_SIZE;
}

// PICA samples VRAM faster than FCRAM, but VRAM also holds the render targets.
// Moves a finished single-level 2D texture into VRAM if at least reserve bytes
// stay free. Call immediately after Begin, before recording any draws.
// The CPU must not modify the texture after promotion.
inline bool MoveTextureToVram(FrameLifecycle &frames, C3D_Tex &texture, u32 reserve = 64 * 1024)
{
    if (!frames.IsOpen() || !texture.data || InVram(texture.data) || texture.maxLevel ||
        C3D_TexGetType(&texture) != GPU_TEX_2D)
        return false;
    const auto refuse = [&](const char *reason) {
        Log::Texture("keep %ux%u format %d in FCRAM: %s (%lu KiB, %lu KiB VRAM free)",
                   texture.width, texture.height, int(texture.fmt), reason,
                   static_cast<unsigned long>(texture.size / 1024), static_cast<unsigned long>(vramSpaceFree() / 1024));
        return false;
    };
    if (vramSpaceFree() < texture.size + reserve)
        return refuse("no room");
    C3D_Tex vram{};
    if (!C3D_TexInitWithParams(&vram, nullptr, {texture.width, texture.height, 0, texture.fmt, GPU_TEX_2D, true}))
        return refuse("allocation failed");
    // Installed titles map VRAM read-only. GX reads the flushed source asynchronously.
    C3D_TexFlush(&texture);
    C3D_TexUpload(&vram, texture.data);
    frames.NoteEntry();
    vram.param = texture.param;
    vram.border = texture.border;
    vram.lodParam = texture.lodParam;
    frames.Retire(texture);
    texture = vram;
    Log::Texture("move %ux%u format %d to VRAM (%lu KiB, %lu KiB VRAM free)", texture.width,
               texture.height, int(texture.fmt), static_cast<unsigned long>(texture.size / 1024),
               static_cast<unsigned long>(vramSpaceFree() / 1024));
    return true;
}
} // namespace TouhouCtr
