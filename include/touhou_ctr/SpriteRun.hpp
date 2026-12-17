#pragma once
#include <touhou_ctr/PixelMath.hpp>
#include <touhou_ctr/Danmaku.hpp>

namespace TouhouCtr
{
// Only for viewport-sized positions whose four edges are nonnegative.
template <class Position> inline void RoundPositiveEdges(const Position &pos, float halfWidth, float halfHeight, float &left, float &right,
                               float &top, float &bottom)
{
    constexpr float bias = 0x1p23f;
    left = (pos.x - halfWidth + bias) - bias;
    right = (pos.x + halfWidth + bias) - bias;
    top = (pos.y - halfHeight + bias) - bias;
    bottom = (pos.y + halfHeight + bias) - bias;
}


// A bullet usually keeps its heading and dimensions while moving. Cache
// just the local corners, leaving translation and clipping live each draw.
template <class Point> struct RotatedShape
{
    float angle, width, height;
    Point corners[4];

    void Update(float heading, float scaledWidth, float scaledHeight)
    {
        // Only nonzero rotations use this path, so zero initialization is invalid.
        if (angle == heading && width == scaledWidth && height == scaledHeight)
            return;
        angle = heading;
        width = scaledWidth;
        height = scaledHeight;
        const auto rotation = RotationFor(angle);
        const float halfWidth = RoundPixel(width * 0.5f);
        const float halfHeight = RoundPixel(height * 0.5f);
        const auto corner = [&](float x, float y) {
            x -= 0.5f;
            y -= 0.5f;
            return Point(x * rotation.cosine + y * rotation.sine, -x * rotation.sine + y * rotation.cosine);
        };
        corners[0] = corner(-halfWidth, -halfHeight);
        corners[1] = corner(halfWidth, -halfHeight);
        corners[2] = corner(-halfWidth, halfHeight);
        corners[3] = corner(halfWidth, halfHeight);
    }
};

template <class Position, class UV, class Reserve>
inline void WriteRepeatedSprites(const Position *positions, unsigned count, float halfWidth, float halfHeight,
                                 PixelGrid<RoundPixel> grid, UV uv0, UV uv1, std::uint32_t color, Reserve reserve)
{
    // Both ends share the same snapped extent for every sprite in the run.
    const float width = grid.Unit() ? 0.f : RoundPixel(halfWidth * 2 * grid.scale);
    const float height = grid.Unit() ? 0.f : RoundPixel(halfHeight * 2 * grid.scale);
    SubmitDanmaku(count, reserve, [&](unsigned i, auto *out) {
        const auto &pos = positions[i];
        float left, right, top, bottom;
        if (!grid.Unit())
        {
            const float x = RoundPixel((pos.x - halfWidth) * grid.scale);
            const float y = RoundPixel((pos.y - halfHeight) * grid.scale);
            left = x * grid.inverse;
            right = (x + width) * grid.inverse;
            top = y * grid.inverse;
            bottom = (y + height) * grid.inverse;
        }
        else if (pos.x >= std::abs(halfWidth) && pos.y >= std::abs(halfHeight))
        {
            RoundPositiveEdges(pos, halfWidth, halfHeight, left, right, top, bottom);
        }
        else
        {
            left = RoundPixel(pos.x - halfWidth);
            right = RoundPixel(pos.x + halfWidth);
            top = RoundPixel(pos.y - halfHeight);
            bottom = RoundPixel(pos.y + halfHeight);
        }
        WriteRectangle(out, left, right, top, bottom, pos.z, uv0.x, uv0.y, uv1.x, uv1.y, color);
    });
}

template <class Point, class Sprite, class Grid, class Reserve, class TextureCoordinates, class Position>
inline void WriteRotatedSprites(const Sprite *bullets, unsigned count, Grid grid, std::uint32_t color,
                                Reserve reserve, TextureCoordinates textureCoordinates, Position position)
{
    SubmitDanmaku(count, reserve, [&](unsigned i, auto *out) {
        const auto &sprite = bullets[i];
        const auto *uv = textureCoordinates(sprite);
        auto &shape = *sprite.shape;
        const auto &pos = position(sprite, shape);
        const Point center(grid.Point(pos.x), grid.Point(pos.y));
        const auto corner = [&](unsigned index) {
            const auto p = shape.corners[index] + center;
            return DanmakuQuad::Point{p.x, p.y};
        };
        const auto &start = uv[0].textureUV;
        const auto &end = uv[3].textureUV;
        DanmakuQuad{corner(0), corner(1), corner(2), corner(3), pos.z,
                    start.x, start.y, end.x, end.y, color}.Write(out);
    });
}
} // namespace TouhouCtr
