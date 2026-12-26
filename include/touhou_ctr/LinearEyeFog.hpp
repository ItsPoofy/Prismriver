#pragma once
#include <citro3d.h>
#include <touhou_ctr/TiledTexture.hpp>

namespace TouhouCtr
{
// Texture unit and combiner stage 1 implement linear eye-space fog. The
// two adjacent texel centers encode visibility 0 and 1, so clipping the
// texture coordinates clamps the result after perspective interpolation.
class LinearEyeFog
{
    C3D_Tex ramp{};
    int rowLocation = -1;

  public:
    LinearEyeFog() = default;
    LinearEyeFog(const LinearEyeFog &) = delete;
    LinearEyeFog &operator=(const LinearEyeFog &) = delete;
    ~LinearEyeFog() { if (ramp.data) C3D_TexDelete(&ramp); }

    bool Initialize(int location)
    {
        rowLocation = location;
        if (location < 0 || !C3D_TexInit(&ramp, 8, 8, GPU_L8))
            return false;
        auto *pixels = static_cast<u8 *>(ramp.data);
        for (unsigned y = 0; y < 8; ++y)
            for (unsigned x = 0; x < 8; ++x)
                pixels[TexelOffset(x, y, 8)] = x ? 255 : 0;
        C3D_TexSetFilter(&ramp, GPU_LINEAR, GPU_LINEAR);
        C3D_TexSetWrap(&ramp, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        C3D_TexFlush(&ramp);
        return true;
    }

    // After successful Initialize, bind with finite eye-space planes and far > near.
    // Use Unbind for disabled or degenerate fog; stages 0 and 2+ are left alone.
    void Bind(C3D_FVec eyeZ, float near, float far, u32 rgba)
    {
        const float scale = -0.125f / (far - near);
        const auto row = FVec4_New(eyeZ.x * scale, eyeZ.y * scale, eyeZ.z * scale,
                                   (eyeZ.w - far) * scale + 0.0625f);
        *C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, rowLocation, 1) = row;
        C3D_TexBind(1, &ramp);
        auto *env = C3D_GetTexEnv(1);
        C3D_TexEnvInit(env);
        C3D_TexEnvSrc(env, C3D_RGB, GPU_PREVIOUS, GPU_CONSTANT, GPU_TEXTURE1);
        C3D_TexEnvFunc(env, C3D_RGB, GPU_INTERPOLATE);
        C3D_TexEnvColor(env, rgba);
    }

    static void Unbind()
    {
        C3D_TexEnvInit(C3D_GetTexEnv(1));
        // citro3d checks the texture type for nonzero units; keep the ramp bound.
    }
};
}
