#pragma once
#include <algorithm>
#include <span>
#include <touhou_ctr/FrameLifecycle.hpp>
#include <touhou_ctr/SpritePipeline.hpp>

namespace TouhouCtr
{
struct SurfaceRect
{
    unsigned left, top, right, bottom;

    bool Fits(unsigned width, unsigned height) const
    {
        return left < right && top < bottom && right <= width && bottom <= height;
    }
};

enum class SurfaceBlend { Replace, Alpha, Additive };
enum class SurfaceAlpha { Preserve, Opaque };

namespace Detail
{
inline bool CanSampleSurface(C3D_Tex &texture, const C3D_RenderTarget &target)
{
    return texture.data && C3D_TexGetType(&texture) == GPU_TEX_2D &&
           !texture.maxLevel && texture.data != target.frameBuf.colorBuf;
}

template <class Vertex>
Vertex *BeginSurfaceDraw(FrameLifecycle &frames, SpritePipeline<Vertex> &pipeline, C3D_RenderTarget &target,
                         unsigned count, C3D_Tex *source, SurfaceBlend blend)
{
    if (!frames.IsOpen() || !target.frameBuf.colorBuf || (source && !CanSampleSurface(*source, target)))
        return nullptr;
    Vertex *vertices = pipeline.Reserve(count);
    if (!vertices || !C3D_FrameDrawOn(&target))
        return nullptr;

    pipeline.Bind();
    auto &state = pipeline.state;
    const auto src = blend == SurfaceBlend::Replace ? GPU_ONE : GPU_SRC_ALPHA;
    auto dst = GPU_ZERO;
    if (blend == SurfaceBlend::Alpha)
        dst = GPU_ONE_MINUS_SRC_ALPHA;
    else if (blend == SurfaceBlend::Additive)
        dst = GPU_ONE;
    state.SetBlend(src, dst, src, dst);
    state.SetDepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    state.SetAlphaTest(false, GPU_ALWAYS, 0);
    state.SetFog(false);

    const auto first = source ? GPU_TEXTURE0 : GPU_PRIMARY_COLOR;
    const auto operation = source ? GPU_MODULATE : GPU_REPLACE;
    state.SetCombiner({first, GPU_PRIMARY_COLOR, first, GPU_PRIMARY_COLOR, operation, operation, 0});

    C3D_Mtx projection;
    Mtx_Ortho(&projection, 0, target.frameBuf.width, target.frameBuf.height, 0, -1, 1, true);
    for (int row = 0; row < 4; ++row)
        state.SetClipRow(pipeline.ClipLocation(), row, projection.r[row]);
    state.SetTextureRows(pipeline.TextureLocation(), FVec4_New(1, 0, 0, 0), FVec4_New(0, 1, 0, 0));
    state.SetTexture(source);
    return vertices;
}

template <class Vertex>
void SubmitSurfaceDraw(FrameLifecycle &frames, SpritePipeline<Vertex> &pipeline, Vertex *vertices,
                       GPU_Primitive_t primitive, unsigned count, bool textured)
{
    pipeline.quads.DrawArrays(primitive, unsigned(vertices - pipeline.Arena()), count);
    frames.NoteDraw();
    Profiler::CountDraw(count, textured);
}
} // namespace Detail

// Copies a color rectangle between GPU surfaces without CPU readback. Coordinates
// count from the top-left of each backing surface. The caller clips to the logical image.
// Submit the caller's queued sprites first; restore its render target and draw
// state afterwards. Both surfaces must remain alive until the GPU is done.
template <class Vertex>
bool BlitSurface(FrameLifecycle &frames, SpritePipeline<Vertex> &pipeline, C3D_Tex &source,
                 SurfaceRect from, C3D_RenderTarget &target, SurfaceRect to,
                 SurfaceAlpha alpha = SurfaceAlpha::Preserve)
{
    if (!from.Fits(source.width, source.height) || !to.Fits(target.frameBuf.width, target.frameBuf.height))
        return false;
    auto *vertices = Detail::BeginSurfaceDraw(frames, pipeline, target, 4, &source, SurfaceBlend::Replace);
    if (!vertices)
        return false;

    const float inverseWidth = 1.f / source.width;
    const float inverseHeight = 1.f / source.height;
    WriteRectangle(vertices, to.left, to.right, to.top, to.bottom, 0,
                   from.left * inverseWidth, 1.f - from.top * inverseHeight,
                   from.right * inverseWidth, 1.f - from.bottom * inverseHeight, 0xffffffff);

    // The bind recorded above is applied at the draw. Restore the shared
    // texture sampler afterwards and force a new bind for later consumers.
    if (alpha == SurfaceAlpha::Opaque)
        pipeline.state.SetCombiner({GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_CONSTANT, GPU_PRIMARY_COLOR,
                                    GPU_REPLACE, GPU_REPLACE, 0xffffffff});
    const u32 originalSampler = source.param;
    C3D_TexSetFilter(&source, GPU_NEAREST, GPU_NEAREST);
    Detail::SubmitSurfaceDraw(frames, pipeline, vertices, GPU_TRIANGLE_STRIP, 4, true);
    source.param = originalSampler;
    pipeline.state.InvalidateTexture();
    return true;
}

// Draw a pretransformed effect strip or fan in target pixels. The caller
// supplies packed colors and normalized GPU texture coordinates (V=1 at top).
// Use a separate captured texture for feedback; never sample the render target.
// Use the same batch boundary as BlitSurface.
template <class Vertex>
bool DrawSurfaceMesh(FrameLifecycle &frames, SpritePipeline<Vertex> &pipeline, C3D_RenderTarget &target,
                     C3D_Tex *source, GPU_Primitive_t primitive, std::span<const Vertex> mesh, SurfaceBlend blend)
{
    if ((primitive != GPU_TRIANGLE_STRIP && primitive != GPU_TRIANGLE_FAN) ||
        mesh.size() < 3 || mesh.size() > pipeline.Capacity())
        return false;
    const auto count = unsigned(mesh.size());
    auto *vertices = Detail::BeginSurfaceDraw(frames, pipeline, target, count, source, blend);
    if (!vertices)
        return false;
    std::copy_n(mesh.data(), count, vertices);
    Detail::SubmitSurfaceDraw(frames, pipeline, vertices, primitive, count, source != nullptr);
    return true;
}

// Unlike a GX framebuffer clear this changes only the requested color pixels
// and preserves depth. Supply color in the sprite shader's packing.
// Use the same batch boundary as BlitSurface.
template <class Vertex>
bool ClearSurfaceRect(FrameLifecycle &frames, SpritePipeline<Vertex> &pipeline, C3D_RenderTarget &target,
                      SurfaceRect rect, u32 color)
{
    if (!rect.Fits(target.frameBuf.width, target.frameBuf.height))
        return false;
    auto *vertices = Detail::BeginSurfaceDraw(frames, pipeline, target, 4, nullptr, SurfaceBlend::Replace);
    if (!vertices)
        return false;
    WriteRectangle(vertices, rect.left, rect.right, rect.top, rect.bottom, 0, 0, 0, 0, 0, color);
    Detail::SubmitSurfaceDraw(frames, pipeline, vertices, GPU_TRIANGLE_STRIP, 4, false);
    return true;
}
} // namespace TouhouCtr
