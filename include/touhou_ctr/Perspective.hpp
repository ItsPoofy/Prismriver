#pragma once
#include <cmath>
#include <cstring>

namespace TouhouCtr
{
enum class ClipDepth { ZeroToOne, MinusOneToOne };

// Cache coefficients per projection convention. Retain each port's original
// arithmetic order so shared tile edges project to identical pixels.
template <ClipDepth Depth>
inline void Perspective(float (&matrix)[4][4], float fov, float aspect, float nearZ, float farZ)
{
    struct Projection
    {
        float fov, aspect, nearZ, farZ;
        float x, y, z, translation;
        bool valid;
    };
    static Projection last{};
    if (!last.valid || last.fov != fov || last.aspect != aspect || last.nearZ != nearZ || last.farZ != farZ)
    {
        last = {fov, aspect, nearZ, farZ, 0, 0, 0, 0, true};
        const float tangent = std::tan(fov * .5f);
        if constexpr (Depth == ClipDepth::ZeroToOne)
        {
            last.y = 1.f / tangent;
            last.x = last.y / aspect;
            last.z = farZ / (farZ - nearZ);
            last.translation = -nearZ * farZ / (farZ - nearZ);
        }
        else
        {
            const float vertical = tangent * nearZ;
            last.x = nearZ / (vertical * aspect);
            last.y = nearZ / vertical;
            last.z = (farZ + nearZ) / (farZ - nearZ);
            last.translation = -nearZ * last.z - nearZ;
        }
    }
    std::memset(matrix, 0, sizeof(matrix));
    matrix[0][0] = last.x;
    matrix[1][1] = last.y;
    matrix[2][2] = last.z;
    matrix[2][3] = 1.f;
    matrix[3][2] = last.translation;
}
} // namespace TouhouCtr
