#pragma once
#include <touhou_ctr/ScreenTypes.hpp>
#include <touhou_ctr/StereoScene.hpp>
#include <algorithm>
#include <cmath>
#include <touhou_ctr/SpritePipeline.hpp>

namespace TouhouCtr
{
// One composition pass spans both displays. Target and material changes flush pending quads.
// Never rearrange translucent primitives to combine nonadjacent textures.
template <class Vertex, bool Bgra> class ScreenBatch
{
    SpritePipeline<Vertex> &pipeline;
    inline static ScreenBatch *active = nullptr;
    C3D_Tex *texture = nullptr;
    unsigned firstVertex = 0;
    unsigned quadCount = 0;
    bool mirrorStereo = false;
    bool worldImage = false;
    bool textureStateBound = false;
    bool alphaMask = false;
    u8 tintStrength = 255;
    float screenWidth = 0;
    float translateX = 0, translateY = 0;

    static u32 Pack(u32 color)
    {
        return Bgra ? SwapRedBlue(color) : color;
    }

    static C3D_Mtx Projection(float width)
    {
        C3D_Mtx matrix;
        Mtx_OrthoTilt(&matrix, 0, width, 240, 0, 1, -1, true);
        return matrix;
    }

  public:
    static void Flush()
    {
        if (active)
            active->Submit();
    }

  private:
    void Submit()
    {
        if (!quadCount)
            return;
        pipeline.quads.Draw(firstVertex, quadCount);
        if (mirrorStereo)
            stereo.Composite(pipeline, worldImage ? texture : nullptr,
                             [&] { pipeline.quads.Draw(firstVertex, quadCount); });
        Profiler::CountDraw(quadCount * 4, texture != nullptr);
        quadCount = 0;
    }

    Vertex *Reserve(C3D_Tex *source, unsigned quads = 1, u8 tint = 255)
    {
        Vertex *out = pipeline.Reserve(4 * quads);
        if (!out)
        {
            Submit();
            return nullptr;
        }
        if (tint != tintStrength)
        {
            Flush();
            auto *mix = C3D_GetTexEnv(1);
            C3D_TexEnvInit(mix);
            if (tint != 255)
            {
                // Blend the modulated RGB with the original texel, leaving
                // the alpha product from stage zero unchanged.
                C3D_TexEnvSrc(mix, C3D_RGB, GPU_PREVIOUS, GPU_TEXTURE0, GPU_CONSTANT);
                C3D_TexEnvColor(mix, Rgba(tint, tint, tint, tint));
                C3D_TexEnvFunc(mix, C3D_RGB, GPU_INTERPOLATE);
            }
            tintStrength = tint;
        }
        if (source != texture || !textureStateBound)
        {
            Flush();
            const bool mask = source && (source->fmt == GPU_A4 || source->fmt == GPU_A8);
            if (!textureStateBound || bool(source) != bool(texture) || mask != alphaMask)
            {
                auto *env = C3D_GetTexEnv(0);
                C3D_TexEnvInit(env);
                if (source)
                {
                    C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR);
                    C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
                    // System font sheets store only glyph coverage.
                    if (mask)
                    {
                        C3D_TexEnvSrc(env, C3D_RGB, GPU_PRIMARY_COLOR);
                        C3D_TexEnvFunc(env, C3D_RGB, GPU_REPLACE);
                    }
                }
                else
                    C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR);
            }
            pipeline.state.SetTexture(source);
            alphaMask = mask;
            texture = source;
            textureStateBound = true;
        }
        if (!quadCount)
            firstVertex = unsigned(out - pipeline.Arena());
        quadCount += quads;
        return out;
    }

  public:
    explicit ScreenBatch(SpritePipeline<Vertex> &sprites) : pipeline(sprites)
    {
        pipeline.BeginComposition();
        pipeline.Bind();
        C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
        C3D_AlphaTest(false, GPU_ALWAYS, 0);
        pipeline.state.SetTextureRows(pipeline.TextureLocation(), FVec4_New(1, 0, 0, 0), FVec4_New(0, 1, 0, 0));
        active = this;
    }
    ScreenBatch(const ScreenBatch &) = delete;
    ScreenBatch &operator=(const ScreenBatch &) = delete;
    ~ScreenBatch()
    {
        Submit();
        active = nullptr;
    }

    // Logical coordinates keep the original 400x240 layout in wide mode.
    static void Begin(C3D_RenderTarget *target) { BeginTarget(target, false); }

    // Native columns let a wide-mode caller place art on all 800 columns.
    static void BeginNative(C3D_RenderTarget *target) { BeginTarget(target, true); }

  private:
    static void BeginTarget(C3D_RenderTarget *target, bool nativeColumns)
    {
        Flush();
        auto *other = stereo.Other(target);
        active->mirrorStereo = other != nullptr;
        if (other)
            C3D_FrameDrawOn(other);
        C3D_FrameDrawOn(target);
        const bool top = target->screen == GFX_TOP;
        const bool wide = top && nativeColumns && target->frameBuf.height == GSP_SCREEN_HEIGHT_TOP_2X;
        active->screenWidth = wide ? 800.f : (top ? 400.f : 320.f);
        static const auto upper = Projection(400);
        static const auto lower = Projection(320);
        static const auto upperWide = Projection(800);
        const auto &matrix = wide ? upperWide : (top ? upper : lower);
        auto &sprites = active->pipeline;
        for (int i = 0; i < 4; ++i)
            sprites.state.SetClipRow(sprites.ClipLocation(), i, matrix.r[i]);
    }

  public:
    static void WorldImage(bool enabled)
    {
        Flush();
        active->worldImage = enabled;
    }

    static void Translate(float x = 0, float y = 0)
    {
        active->translateX = x;
        active->translateY = y;
    }

    // Submit a single effect before restoring the ordinary texture combiner.
    static void Composite(bool addRgb, bool subtractAlpha)
    {
        if (!active || !active->quadCount)
            return;
        auto *env = C3D_GetTexEnv(0);
        C3D_TexEnvFunc(env, C3D_RGB, addRgb ? GPU_ADD : GPU_MODULATE);
        C3D_TexEnvFunc(env, C3D_Alpha, subtractAlpha ? GPU_SUBTRACT : GPU_MODULATE);
        Flush();
        active->textureStateBound = false;
    }

    // Cached vertices already use the pipeline's color packing and screen coordinates.
    template <unsigned N> static bool CachedQuads(C3D_Tex &source, const Vertex (&vertices)[N])
    {
        static_assert(N && N % 4 == 0);
        if (!active)
            return false;
        auto *out = active->Reserve(&source, N / 4);
        if (!out)
            return false;
        std::copy_n(vertices, N, out);
        return true;
    }

    static bool Image(ScreenImage image, float x, float y, u32 color, float sx, float sy, u8 tint = 255)
    {
        return GradientImage(image, x, y, color, color, sx, sy, tint);
    }

    static bool GradientImage(ScreenImage image, float x, float y, u32 top, u32 bottom, float sx, float sy, u8 tint = 255)
    {
        if (!active || !image.subtex)
            return false;
        x += active->translateX;
        y += active->translateY;
        const auto &sub = *image.subtex;
        const float right = x + sub.width * sx;
        const float lower = y + sub.height * sy;
        if (!((top | bottom) >> 24) || (x < 0 && right < 0) || (y < 0 && lower < 0) ||
            (x > active->screenWidth && right > active->screenWidth) || (y > 240 && lower > 240))
            return true;
        auto *out = active->Reserve(image.tex, 1, tint);
        if (!out)
            return false;
        WriteRectangle(out, x, right, y, lower, 0, sub.left, sub.top, sub.right, sub.bottom, Pack(top));
        if (Tex3DS_SubTextureRotated(&sub))
            SetAtlasUV(out, sub);
        if (bottom != top)
            out[2].diffuse = out[3].diffuse = std::bit_cast<decltype(Vertex::diffuse)>(Pack(bottom));
        return true;
    }

    static void SetAtlasUV(Vertex *out, const Tex3DS_SubTexture &sub)
    {
        Tex3DS_SubTextureTopLeft(&sub, &out[0].textureUV.x, &out[0].textureUV.y);
        Tex3DS_SubTextureTopRight(&sub, &out[1].textureUV.x, &out[1].textureUV.y);
        Tex3DS_SubTextureBottomLeft(&sub, &out[2].textureUV.x, &out[2].textureUV.y);
        Tex3DS_SubTextureBottomRight(&sub, &out[3].textureUV.x, &out[3].textureUV.y);
    }

    static bool Rotated(ScreenImage image, float x, float y, float angle, u32 color, float sx, float sy)
    {
        if (!active || !image.subtex)
            return false;
        x += active->translateX;
        y += active->translateY;
        if (!(color >> 24))
            return true;
        const auto &sub = *image.subtex;
        const float w = sub.width * sx * .5f;
        const float h = sub.height * sy * .5f;
        auto *out = active->Reserve(image.tex);
        if (!out)
            return false;
        WriteRectangle(out, -w, w, -h, h, 0, sub.left, sub.top, sub.right, sub.bottom, Pack(color));
        if (Tex3DS_SubTextureRotated(&sub))
            SetAtlasUV(out, sub);
        const float sine = std::sin(angle);
        const float cosine = std::cos(angle);
        for (unsigned i = 0; i < 4; ++i)
        {
            auto &pos = out[i].position;
            const float dx = pos.x * cosine - pos.y * sine;
            const float dy = pos.y * cosine + pos.x * sine;
            pos.x = x + dx;
            pos.y = y + dy;
        }
        return true;
    }

    static bool Blit(ScreenImage image, float x, float y, Tint tint = {}, float sx = 1, float sy = 1)
    {
        return Image(image, x, y, tint.color, sx, sy, tint.strength);
    }

    static void Centered(ScreenImage image, float x, float y, float angle, float scale, u8 alpha)
    {
        Rotated(image, x, y, angle, Rgba(255, 255, 255, alpha), scale, scale);
    }

    static bool Rectangle(float x, float y, float z, float width, float height, u32 tl, u32 tr, u32 bl, u32 br)
    {
        if (active)
        {
            if (auto *out = active->Reserve(nullptr))
            {
                x += active->translateX;
                y += active->translateY;
                WriteRectangle(out, x, x + width, y, y + height, z, 0, 0, 0, 0, Pack(tl));
                using Color = decltype(Vertex::diffuse);
                out[1].diffuse = std::bit_cast<Color>(Pack(tr));
                out[2].diffuse = std::bit_cast<Color>(Pack(bl));
                out[3].diffuse = std::bit_cast<Color>(Pack(br));
                return true;
            }
        }
        return false;
    }

    static bool Triangle(float x0, float y0, float x1, float y1, float x2, float y2, u32 color)
    {
        if (active)
        {
            if (auto *out = active->Reserve(nullptr))
            {
                x0 += active->translateX;
                x1 += active->translateX;
                x2 += active->translateX;
                y0 += active->translateY;
                y1 += active->translateY;
                y2 += active->translateY;
                const auto packed = std::bit_cast<decltype(Vertex::diffuse)>(Pack(color));
                out[0] = {{x0, y0, 0}, {}, packed};
                out[1] = {{x1, y1, 0}, {}, packed};
                out[2] = {{x2, y2, 0}, {}, packed};
                // The second triangle in the shared index pattern has zero area.
                out[3] = out[2];
                return true;
            }
        }
        return false;
    }

    static bool Solid(float x, float y, float z, float width, float height, u32 color)
    {
        return Rectangle(x, y, z, width, height, color, color, color, color);
    }
};
} // namespace TouhouCtr
