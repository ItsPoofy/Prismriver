#pragma once
#include <algorithm>
#include <cmath>

namespace TouhouCtr
{
// Reuse the last rejecting plane for static stage instances. Callers can keep
// one value per instance while the camera scrolls through a stage.
template <class FrustumType, class Vector> inline bool VisibleWithHint(const FrustumType &frustum, Vector origin,
                                                                       Vector size, unsigned &rejectPlane)
{
    return frustum.Visible(origin, size, rejectPlane);
}

// Clip planes for column-indexed matrices with a downward stage Y axis.
template <class Vector> class Frustum
{
    struct Plane
    {
        float x, y, z, w;
    };
    Plane planes[7];

  public:
    template <class Matrix> explicit Frustum(const Matrix &clip)
    {
        for (int axis = 0; axis < 3; axis++)
            for (int side = 0; side < 2; side++)
            {
                const float sign = side ? -1.f : 1.f;
                planes[axis * 2 + side] = {clip.m[0][3] + sign * clip.m[0][axis], clip.m[1][3] + sign * clip.m[1][axis],
                                           clip.m[2][3] + sign * clip.m[2][axis],
                                           clip.m[3][3] + sign * clip.m[3][axis]};
            }
        planes[6] = {clip.m[0][3], clip.m[1][3], clip.m[2][3], clip.m[3][3]};
    }
    bool Visible(Vector origin, Vector size) const
    {
        unsigned rejectPlane = 0;
        return Visible(origin, size, rejectPlane);
    }
    bool Visible(Vector origin, Vector size, unsigned &rejectPlane) const
    {
        const float endX = origin.x + size.x, endY = origin.y - size.y, endZ = origin.z + size.z;
        const float lowX = std::min(origin.x, endX), highX = std::max(origin.x, endX);
        const float lowY = std::min(origin.y, endY), highY = std::max(origin.y, endY);
        const float lowZ = std::min(origin.z, endZ), highZ = std::max(origin.z, endZ);
        // Evaluate the box's furthest point along each plane normal. This is
        // the same common-plane rejection as eight projected corners, with
        // the camera planes prepared once for the entire stage draw pass.
        // A scrolling instance usually stays behind the same plane for
        // many frames. Test that plane first against the current camera.
        for (unsigned i = 0; i < 7; ++i)
        {
            const unsigned index = i == 0 ? rejectPlane : (i == rejectPlane ? 0 : i);
            const auto &p = planes[index];
            const float x = p.x * (p.x < 0 ? lowX : highX);
            const float y = p.y * (p.y < 0 ? lowY : highY);
            const float z = p.z * (p.z < 0 ? lowZ : highZ);
            const float maximum = x + y + z + p.w;
            if (maximum >= 0)
                continue;
            // Conservative rounding margin keeps edge-touching geometry;
            // it may draw a little extra, but never opens clipping cracks.
            const float margin = (std::abs(x) + std::abs(y) + std::abs(z) + std::abs(p.w) + 1) * 1.e-5f;
            if (maximum < -margin)
            {
                rejectPlane = index;
                return false;
            }
        }
        return true;
    }
};

// Project the center and one edge using the same view-projection matrix.
// Distance includes depth, matching the original billboard scale.
template <class Vector, class Viewport, class Matrix>
inline float ProjectBillboard(Vector &screen, Vector &position, const Vector &right, float width,
                              float scale, Viewport &viewport, Matrix &transform)
{
    screen.Project(&position, &viewport, &transform);
    Vector edge = position + right * width * scale;
    Vector projectedEdge;
    projectedEdge.Project(&edge, &viewport, &transform);
    Vector span = projectedEdge - screen;
    return span.Length() / width;
}
} // namespace TouhouCtr
