#pragma once
#include <touhou_ctr/TopScreenOutput.hpp>

namespace TouhouCtr
{
// The ports render the playfield to a texture before composing the two screens.
// Keep the existing texture for the left eye and for shared UI and captures.
class StereoScene
{
    TopScreenOutput output;
    C3D_Tex texture{};
    C3D_RenderTarget *world = nullptr;
    C3D_RenderTarget *left = nullptr, *right = nullptr;
    float rightEyeStrength = 0;
    bool packedSideBySide = false;
    bool perspectiveSubmitted = false; // A right-eye world image is useful only after a perspective draw.

  public:
    C3D_RenderTarget *Initialize(unsigned width)
    {
        if (!output.Configure(TopScreenMode::Stereo) && !output.Configure(TopScreenMode::Mono))
            return nullptr;
        if (output.Mode() == TopScreenMode::Stereo)
        {
            if (C3D_TexInitVRAM(&texture, width, 256, GPU_RGBA8))
            {
                C3D_TexSetFilter(&texture, GPU_LINEAR, GPU_LINEAR);
                C3D_TexSetWrap(&texture, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
                world = C3D_RenderTargetCreateFromTex(&texture, GPU_TEXFACE_2D, 0, GPU_RB_DEPTH16);
            }
            if (!world)
            {
                Shutdown();
                if (!output.Configure(TopScreenMode::Mono))
                    return nullptr;
            }
        }
        left = output.Views(0).views[0].target;
        return left;
    }

    void Shutdown()
    {
        if (world)
            C3D_RenderTargetDelete(world);
        if (texture.data)
            C3D_TexDelete(&texture);
        texture = {};
        left = right = world = nullptr;
        rightEyeStrength = 0;
        output.Shutdown();
    }

    void Begin(bool sideBySide = false)
    {
        const auto views = output.Views();
        rightEyeStrength = views.views[1].eye;
        right = views.views[1].target;
        packedSideBySide = sideBySide;
        perspectiveSubmitted = false;
    }

    C3D_RenderTarget *World() const { return right && !packedSideBySide ? world : nullptr; }
    C3D_RenderTarget *Other(C3D_RenderTarget *target) const { return perspectiveSubmitted && target == left ? right : nullptr; }
    void ClearTop(u32 color)
    {
        if (right && perspectiveSubmitted)
            C3D_RenderTargetClear(right, C3D_CLEAR_COLOR, color, 0);
    }

    // Both eyes use the same vertices, viewport and animation state. Only
    // perspective scenery has disparity. Orthographic sprites converge at zero.
    template<class Draw>
    void Submit(C3D_RenderTarget *scene, int clip, float convergence, float halfWidth, Draw draw,
                int x0 = 0, int y0 = 0, int width = 0, int height = 0)
    {
        if (!right || !scene)
        {
            draw();
            return;
        }
        const bool perspective = convergence > 0 && halfWidth > 0;
        C3D_FVec originalClipRow, rightClipRow;
        if (perspective)
        {
            perspectiveSubmitted = true;
            const auto *rows = &C3D_FVUnif[GPU_VERTEX_SHADER][clip];
            originalClipRow = rows[0];
            // Both eyes converge at the near plane. Compute the displacement once.
            auto delta = rows[3];
            delta.w -= convergence;
            delta = FVec4_Scale(delta, rightEyeStrength * 2.f / halfWidth);
            rightClipRow = FVec4_Add(originalClipRow, delta);
            *C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, clip, 1) = FVec4_Subtract(originalClipRow, delta);
        }
        draw();
        C3D_FrameBuf original{};
        if (!packedSideBySide)
        {
            original = *C3D_GetFrameBuf();
            auto other = world->frameBuf;
            other.depthMask = original.depthMask;
            C3D_SetFrameBuf(&other);
        }
        else
        {
            C3D_SetViewport(x0 + 512, y0, width, height);
            C3D_SetScissor(GPU_SCISSOR_NORMAL, x0 + 512, y0, 512 + x0 + width, y0 + height);
        }
        if (perspective)
            *C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, clip, 1) = rightClipRow;
        draw();
        if (perspective)
            *C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, clip, 1) = originalClipRow;
        if (!packedSideBySide)
            C3D_SetFrameBuf(&original);
        else
        {
            C3D_SetViewport(x0, y0, width, height);
            C3D_SetScissor(GPU_SCISSOR_NORMAL, x0, y0, x0 + width, y0 + height);
        }
    }

    template<class Pipeline, class Draw>
    void Composite(Pipeline &pipeline, C3D_Tex *source, Draw draw)
    {
        C3D_SetFrameBuf(&right->frameBuf);
        if (source)
        {
            if (!packedSideBySide)
                pipeline.state.SetTexture(&texture);
            const float u = packedSideBySide ? 1.f : float(source->width) / texture.width;
            const float v = packedSideBySide ? 1.f : float(source->height) / texture.height;
            pipeline.state.SetTextureRows(pipeline.TextureLocation(),
                FVec4_New(u, 0, 0, packedSideBySide ? .5f : 0.f), FVec4_New(0, v, 0, 0));
        }
        draw();
        if (source)
        {
            pipeline.state.SetTexture(source);
            pipeline.state.SetTextureRows(pipeline.TextureLocation(),
                FVec4_New(1, 0, 0, 0), FVec4_New(0, 1, 0, 0));
        }
        C3D_SetFrameBuf(&left->frameBuf);
    }
};

inline StereoScene stereo;
} // namespace TouhouCtr
