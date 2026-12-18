#include <citro3d.h>
#include <cstring>

// Citro3D calls C3D_UpdateUniforms for both shader stages before every draw and
// scans all 96 float uniform flags each time. Skip the call when no uniform of
// that stage is dirty. Shader constants are only marked dirty together with
// the bool uniforms, so this check covers every upload the call could make.
extern "C" void __real_C3D_UpdateUniforms(GPU_SHADER_TYPE type);

namespace
{
bool AnySet(const bool *flags, unsigned count)
{
    unsigned bits = 0;
    unsigned index = 0;
    for (; index + 4 <= count; index += 4)
    {
        unsigned word;
        std::memcpy(&word, flags + index, sizeof(word));
        bits |= word;
    }
    for (; index < count; index++)
        bits |= flags[index];
    return bits != 0;
}
} // namespace

extern "C" void __wrap_C3D_UpdateUniforms(GPU_SHADER_TYPE type)
{
    if (C3D_BoolUnifsDirty[type] || AnySet(C3D_FVUnifDirty[type], C3D_FVUNIF_COUNT) ||
        AnySet(C3D_IVUnifDirty[type], C3D_IVUNIF_COUNT))
        __real_C3D_UpdateUniforms(type);
}
