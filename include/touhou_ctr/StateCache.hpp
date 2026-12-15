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
// after anything else (citro2d, render target switches, applet resume) may
// have changed citro3d's state behind this cache.
class StateCache
{
    struct Blend
    {
        GPU_BLENDFACTOR srcColor, dstColor, srcAlpha, dstAlpha;
        bool operator==(const Blend &) const = default;
    };
    struct Test
    {
        bool enable;
        GPU_TESTFUNC function;
        int value;
        bool operator==(const Test &) const = default;
    };
    struct DepthMapping
    {
        float scale, offset;
        bool operator==(const DepthMapping &other) const
        {
            return std::memcmp(this, &other, sizeof(other)) == 0;
        }
    };
    struct Rectangle
    {
        u32 x, y, width, height;
        bool operator==(const Rectangle &) const = default;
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
    Slot<Test> alphaTest, depthTest;
    Slot<DepthMapping> depthMap;
    Slot<Combiner> combiner;
    Slot<C3D_Tex *> texture;
    Slot<Rectangle> viewport, scissor;
    Slot<bool> fog;
    Slot<u32> fogColor;
    C3D_FVec uniforms[8];
    bool uniformValid[8]{};

  public:
    void Invalidate()
    {
        blend.valid = alphaTest.valid = depthTest.valid = depthMap.valid = false;
        combiner.valid = texture.valid = viewport.valid = scissor.valid = false;
        fog.valid = fogColor.valid = false;
        for (auto &valid : uniformValid)
            valid = false;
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
        if (depthTest.Update({enable, function, int(mask)}))
            C3D_DepthTest(enable, function, mask);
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
    // Vertex shader float uniform rows 0-7.
    void SetUniform(int row, float x, float y, float z, float w)
    {
        const C3D_FVec next{.w = w, .z = z, .y = y, .x = x};
        if (uniformValid[row] && std::memcmp(&uniforms[row], &next, sizeof(next)) == 0)
            return;
        uniforms[row] = next;
        uniformValid[row] = true;
        C3D_FVUnifSet(GPU_VERTEX_SHADER, row, x, y, z, w);
    }
};
} // namespace TouhouCtr
