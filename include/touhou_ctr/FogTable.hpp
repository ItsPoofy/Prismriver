#pragma once
#include <citro3d.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace TouhouCtr
{
// Inputs of a linear D3D-style fog ramp over PICA's depth buffer.
struct FogRange
{
    float m22, m23, m32, m33; // Projection terms that map depth back to view Z.
    float depthNear, depthFar;
    float fogNear, fogFar;
    bool operator==(const FogRange &) const = default;
};

// Builds fog LUTs on demand and keeps the most recent four, since stages
// alternate between a few projections.
class FogTables
{
    struct Entry
    {
        FogRange range{};
        C3D_FogLut lut{};
        bool valid = false;
    };
    Entry entries[4];
    unsigned next = 0;

  public:
    void Clear()
    {
        for (auto &entry : entries)
            entry.valid = false;
    }
    C3D_FogLut &For(const FogRange &range)
    {
        for (auto &entry : entries)
            if (entry.valid && std::memcmp(&entry.range, &range, sizeof(range)) == 0)
                return entry.lut;
        auto &entry = entries[next++ % 4];
        float data[256], previous = 0;
        for (int i = 0; i <= 128; i++)
        {
            const float depth = i / 128.0f;
            const float ndc = 2 * (depth - range.depthNear) / (range.depthFar - range.depthNear) - 1;
            const float denominator = ndc * range.m23 - range.m22;
            const float viewZ = std::abs((range.m32 - ndc * range.m33) / denominator);
            const float value = std::clamp((range.fogFar - viewZ) / (range.fogFar - range.fogNear), 0.0f, 1.0f);
            if (i < 128)
                data[i] = value;
            if (i > 0)
                data[i + 127] = value - previous;
            previous = value;
        }
        FogLut_FromArray(&entry.lut, data);
        entry.range = range;
        entry.valid = true;
        return entry.lut;
    }
    // Binds the ramp for a D3D projection matrix and depth range.
    void Bind(const float (&projection)[4][4], float depthNear, float depthFar, float fogNear, float fogFar)
    {
        C3D_FogLutBind(&For({projection[2][2], projection[2][3], projection[3][2], projection[3][3], depthNear,
                             depthFar, fogNear, fogFar}));
    }
};
} // namespace TouhouCtr
