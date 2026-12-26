#pragma once
#include <touhou_ctr/TopScreenOutput.hpp>

namespace TouhouCtr
{
// The ports render the playfield to a texture before composing the two screens.
// Keep the existing texture for the left eye and for shared UI and captures.
class StereoScene
{
    TopScreenOutput output;
    C3D_RenderTarget *left = nullptr, *right = nullptr;
    float rightEyeStrength = 0;
    bool packedSideBySide = false;
    bool perspectiveSubmitted = false; // A right-eye world image is useful only after a perspective draw.

  public:
    C3D_RenderTarget *Initialize()
    {
        if (!output.Configure(TopScreenMode::Stereo) && !output.Configure(TopScreenMode::Mono))
            return nullptr;
        left = output.Views(0).views[0].target;
        return left;
    }

    void Shutdown()
    {
        left = right = nullptr;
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

    bool Enabled() const { return right != nullptr; }
    C3D_RenderTarget *Other(C3D_RenderTarget *target) const { return perspectiveSubmitted && target == left ? right : nullptr; }
    void ClearTop(u32 color)
    {
        if (right && perspectiveSubmitted)
            C3D_RenderTargetClear(right, C3D_CLEAR_COLOR, color, 0);
    }

    // Both eyes use the same vertices, viewport and animation state. Only
    // perspective scenery has disparity. Orthographic sprites converge at zero.
    template<class State, class Draw>
    void Submit(State &state, int clip, float convergence, float halfWidth, Draw draw)
    {
        if (!right)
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
        // Both eyes share one color/depth target. Moving the viewport avoids
        // flushing the PICA framebuffer cache for every translucent batch.
        state.OffsetViewport(packedSideBySide ? 512 : 0, packedSideBySide ? 0 : 256);
        if (perspective)
            *C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, clip, 1) = rightClipRow;
        draw();
        if (perspective)
            *C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, clip, 1) = originalClipRow;
        state.OffsetViewport(0, 0);
    }

    template<class Pipeline, class Draw>
    void Composite(Pipeline &pipeline, C3D_Tex *source, Draw draw)
    {
        C3D_SetFrameBuf(&right->frameBuf);
        if (source)
        {
            pipeline.state.SetTextureRows(pipeline.TextureLocation(),
                FVec4_New(1, 0, 0, packedSideBySide ? .5f : 0.f),
                FVec4_New(0, 1, 0, packedSideBySide ? 0.f : .5f));
        }
        draw();
        if (source)
        {
            pipeline.state.SetTextureRows(pipeline.TextureLocation(),
                FVec4_New(1, 0, 0, 0), FVec4_New(0, 1, 0, 0));
        }
        C3D_SetFrameBuf(&left->frameBuf);
    }
};

inline StereoScene stereo;
} // namespace TouhouCtr
