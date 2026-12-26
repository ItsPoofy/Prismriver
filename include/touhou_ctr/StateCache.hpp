#pragma once
#include <citro3d.h>
#include <cstring>

namespace TouhouCtr
{
// First texture combiner stage. Sprite renderers only use stage 0.
struct Combiner
{
    GPU_TEVSRC rgbSource0, rgbSource1, alphaSource0, alphaSource1;
    GPU_COMBINEFUNC rgbFunction, alphaFunction;
    u32 constant;
    bool operator==(const Combiner &) const = default;
};

// Forwards fixed-function state to citro3d only when it changes. Invalidate
// after anything else (render target switches, applet resume) may
// have changed citro3d's state behind this cache.
class StateCache
{
    struct Blend
    {
        GPU_BLENDFACTOR srcColor, dstColor, srcAlpha, dstAlpha;
        bool operator==(const Blend &) const = default;
    };
    struct AlphaTestState
    {
        bool enable;
        GPU_TESTFUNC function;
        int reference;
        bool operator==(const AlphaTestState &) const = default;
    };
    struct DepthTestState
    {
        bool enable;
        GPU_TESTFUNC function;
        int writeMask;
        bool operator==(const DepthTestState &) const = default;
    };
    struct DepthMapping
    {
        float scale, offset;
        bool operator==(const DepthMapping &other) const
        {
            return std::memcmp(this, &other, sizeof(other)) == 0;
        }
    };
    struct Viewport
    {
        u32 x, y, width, height;
        bool operator==(const Viewport &) const = default;
    };
    struct ScissorBounds
    {
        u32 left, top, right, bottom;
        bool operator==(const ScissorBounds &) const = default;
    };

    template <class T> struct Slot
    {
        T value{};
        bool valid = false;
        bool Update(const T &next)
        {
            if (valid && value == next)
                return false;
            value = next;
            valid = true;
            return true;
        }
    };
    Slot<Blend> blend;
    Slot<AlphaTestState> alphaTest;
    Slot<DepthTestState> depthTest;
    Slot<bool> depthAccess;
    Slot<DepthMapping> depthMap;
    Slot<Combiner> combiner;
    Slot<C3D_Tex *> texture;
    Slot<Viewport> viewport;
    Slot<ScissorBounds> scissor;
    Slot<bool> fog;
    int textureUniform = -1;
    int clipUniform = -1;
    Slot<u32> fogColor;

  public:
    void Invalidate()
    {
        blend.valid = alphaTest.valid = depthTest.valid = depthAccess.valid = depthMap.valid = false;
        combiner.valid = texture.valid = viewport.valid = scissor.valid = false;
        fog.valid = fogColor.valid = false;
        textureUniform = -1;
        clipUniform = -1;
    }
    // Both equations add, as in every sprite blend these games use.
    void SetBlend(GPU_BLENDFACTOR srcColor, GPU_BLENDFACTOR dstColor, GPU_BLENDFACTOR srcAlpha,
                  GPU_BLENDFACTOR dstAlpha)
    {
        if (blend.Update({srcColor, dstColor, srcAlpha, dstAlpha}))
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, srcColor, dstColor, srcAlpha, dstAlpha);
    }
    void SetAlphaTest(bool enable, GPU_TESTFUNC function, int reference)
    {
        if (alphaTest.Update({enable, function, reference}))
            C3D_AlphaTest(enable, function, reference);
    }
    void SetDepthTest(bool enable, GPU_TESTFUNC function, GPU_WRITEMASK mask)
    {
        if (!depthTest.Update({enable, function, int(mask)}))
            return;
        C3D_DepthTest(enable, function, mask);
        // PICA reads and writes the depth buffer for every fragment while the
        // target's depth access is on, even when the test always passes and
        // nothing is written. Sprites drawn that way skip depth memory. The
        // target is rebound, after a flush, only when the access changes.
        const bool access = (mask & GPU_WRITE_DEPTH) || (enable && function != GPU_ALWAYS);
        if (depthAccess.Update(access))
            if (C3D_FrameBuf *target = C3D_GetFrameBuf(); target->depthBuf)
                target->depthMask = access ? 0x2 : 0;
    }
    void SetDepthMap(float scale, float offset)
    {
        if (depthMap.Update({scale, offset}))
            C3D_DepthMap(true, scale, offset);
    }
    void SetCombiner(const Combiner &next)
    {
        if (!combiner.Update(next))
            return;
        auto *environment = C3D_GetTexEnv(0);
        C3D_TexEnvSrc(environment, C3D_RGB, next.rgbSource0, next.rgbSource1, GPU_PRIMARY_COLOR);
        C3D_TexEnvSrc(environment, C3D_Alpha, next.alphaSource0, next.alphaSource1, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_RGB, next.rgbFunction);
        C3D_TexEnvFunc(environment, C3D_Alpha, next.alphaFunction);
        C3D_TexEnvColor(environment, next.constant);
    }
    // A change in depth bias or viewport often affects only part of the projection.
    // Compare against citro3d's own rows, forcing all four after invalidation.
    void SetClipRow(int location, int row, C3D_FVec value)
    {
        const int index = location + row;
        if (clipUniform != location ||
            std::memcmp(&C3D_FVUnif[GPU_VERTEX_SHADER][index], &value, sizeof(value)) != 0)
            *C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, index, 1) = value;
        if (row == 3)
            clipUniform = location;
    }
    // Most sprite sheets share the same UV mapping. Compare the exact shader rows
    // so a texture switch does not dirty unchanged uniforms.
    void SetTextureRows(int location, C3D_FVec u, C3D_FVec v)
    {
        auto *rows = &C3D_FVUnif[GPU_VERTEX_SHADER][location];
        if (textureUniform == location && std::memcmp(rows, &u, sizeof(u)) == 0 &&
            std::memcmp(rows + 1, &v, sizeof(v)) == 0)
            return;
        textureUniform = location;
        rows = C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, location, 2);
        rows[0] = u;
        rows[1] = v;
    }
    // Returns whether the binding changed.
    bool SetTexture(C3D_Tex *next)
    {
        if (!texture.Update(next))
            return false;
        C3D_TexBind(0, next);
        return true;
    }
    // Forget the bound texture after its parameters change in place.
    void InvalidateTexture() { texture.valid = false; }
    // citro3d disables the scissor whenever the viewport changes.
    void SetViewport(u32 x, u32 y, u32 width, u32 height)
    {
        if (!viewport.Update({x, y, width, height}))
            return;
        C3D_SetViewport(x, y, width, height);
        scissor.valid = false;
    }
    void SetScissor(u32 left, u32 top, u32 right, u32 bottom)
    {
        if (scissor.Update({left, top, right, bottom}))
            C3D_SetScissor(GPU_SCISSOR_NORMAL, left, top, right, bottom);
    }
    // Stereo draws use the cached left-eye bounds as the reference for both eyes.
    void OffsetViewport(u32 x, u32 y) const
    {
        const auto &v = viewport.value;
        const auto &s = scissor.value;
        C3D_SetViewport(v.x + x, v.y + y, v.width, v.height);
        C3D_SetScissor(GPU_SCISSOR_NORMAL, s.left + x, s.top + y, s.right + x, s.bottom + y);
    }
    void SetFog(bool enable)
    {
        if (fog.Update(enable))
            C3D_FogGasMode(enable ? GPU_FOG : GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
    }
    void SetFogColor(u32 color)
    {
        if (fogColor.Update(color))
            C3D_FogColor(color);
    }
};
} // namespace TouhouCtr
