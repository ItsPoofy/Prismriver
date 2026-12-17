#pragma once

namespace TouhouCtr
{
// Keep the original operation order when locating a beam and its start flare.
// Ports supply their own angle interpolation, anchor and sprite scale rules.
enum class FlareFallback { Negative, NonPositive };

struct LaserGeometry
{
    float x, y, cosine, sine, start, end;

    float Length() const { return end - start; }
    float Midpoint() const { return Length() * 0.5f + start; }
    float X(float distance) const { return cosine * distance + x; }
    float Y(float distance) const { return sine * distance + y; }

    // Draw the body first, followed by the optional start flare. Ports control
    // the exact zero-scale transition and apply their own viewport offsets.
    template <FlareFallback Fallback, class Body, class Flare>
    void Draw(float width, float speed, bool allowFlare, Body body, Flare flare) const
    {
        const float center = Midpoint();
        body(X(center), Y(center), Length());
        if (!allowFlare || !(start < 16.f || speed == 0.f))
            return;

        const float fullScale = width / 10.f;
        float scale = fullScale * ((16.f - start) / 16.f);
        if (scale < 0.f || (Fallback == FlareFallback::NonPositive && scale == 0.f))
            scale = fullScale;
        flare(X(start), Y(start), scale);
    }
};
} // namespace TouhouCtr
