#pragma once
#include <touhou_ctr/ScreenTarget.hpp>

namespace TouhouCtr
{
enum class TopScreenMode { Mono, Stereo, Wide };

struct TopScreenView
{
    C3D_RenderTarget *target;
    float eye; // Left is negative; right is positive. Magnitude follows the slider.

    // Offset a centered Citro3D perspective matrix. Separation is the full eye
    // distance at maximum slider strength. Convergence must be positive and
    // use the same units. Tilt must match the projection's screen orientation.
    C3D_Mtx Perspective(C3D_Mtx projection, float separation, float convergence, bool tilt = false) const
    {
        if (eye == 0.f)
            return projection;

        // Translate the eye, then shift the frustum to keep points on the
        // convergence plane at their original horizontal screen position.
        auto &horizontal = projection.r[tilt ? 1 : 0];
        const float offset = horizontal.x * eye * separation * .5f;
        horizontal.w -= offset;
        horizontal.z += offset * projection.r[3].z / convergence;
        return projection;
    }
};

struct TopScreenViews
{
    TopScreenView views[2]{};
    unsigned count = 0;

    const TopScreenView *begin() const { return views; }
    const TopScreenView *end() const { return views + count; }
};

namespace Detail
{
constexpr TopScreenMode SupportedTopScreenMode(TopScreenMode mode, u8 model)
{
    if (model > CFG_MODEL_N2DSXL || model == CFG_MODEL_2DS ||
        (model == CFG_MODEL_N2DSXL && mode == TopScreenMode::Stereo))
        return TopScreenMode::Mono;
    return mode;
}

inline TopScreenMode ResolveTopScreenMode(TopScreenMode mode)
{
    if (mode == TopScreenMode::Mono)
        return mode;
    if (R_FAILED(cfguInit()))
        return TopScreenMode::Mono;
    u8 model = 0xff;
    const Result result = CFGU_GetSystemModel(&model);
    cfguExit();
    return R_SUCCEEDED(result) ? SupportedTopScreenMode(mode, model) : TopScreenMode::Mono;
}
} // namespace Detail

// Creates the top-screen output targets. Use one owner for the top screen;
// create the bottom target separately. Configure and destroy between frames,
// after graphics initialization and before C3D_Fini.
class TopScreenOutput
{
    C3D_RenderTarget *left = nullptr;
    C3D_RenderTarget *right = nullptr;
    TopScreenMode mode = TopScreenMode::Mono;

  public:
    TopScreenOutput() = default;
    TopScreenOutput(const TopScreenOutput &) = delete;
    TopScreenOutput &operator=(const TopScreenOutput &) = delete;
    ~TopScreenOutput() { Shutdown(); }

    // Unsupported hardware falls back to mono. Allocation failure leaves the
    // current output in place. Read Mode() for the active mode.
    bool Configure(TopScreenMode requested)
    {
        const auto next = Detail::ResolveTopScreenMode(requested);
        if (left && mode == next)
            return true;

        const bool wide = next == TopScreenMode::Wide;
        auto *newLeft = Detail::CreateScreenBuffer(wide ? GSP_SCREEN_HEIGHT_TOP_2X : GSP_SCREEN_HEIGHT_TOP);
        if (!newLeft)
            return false;

        C3D_RenderTarget *newRight = nullptr;
        if (next == TopScreenMode::Stereo)
        {
            newRight = Detail::CreateScreenBuffer(GSP_SCREEN_HEIGHT_TOP);
            if (!newRight)
            {
                C3D_RenderTargetDelete(newLeft);
                return false;
            }
        }

        ReleaseTargets();
        if (wide)
            gfxSetWide(true);
        else
            gfxSet3D(next == TopScreenMode::Stereo);
        left = newLeft;
        right = newRight;
        mode = next;
        Detail::LinkScreenBuffer(left, GFX_TOP, GFX_LEFT);
        if (right)
            Detail::LinkScreenBuffer(right, GFX_TOP, GFX_RIGHT);
        return true;
    }

    void Shutdown()
    {
        if (!left)
            return;
        ReleaseTargets();
        gfxSet3D(false);
        mode = TopScreenMode::Mono;
    }

    TopScreenMode Mode() const { return mode; }

    // Sample the slider once per rendered frame. With the slider down, draw
    // only the centered left output. Views borrow the configured targets.
    TopScreenViews Views() const { return Views(right ? osGet3DSliderState() : 0.f); }

    TopScreenViews Views(float slider) const
    {
        if (!left)
            return {};
        if (right && slider > 0.f)
        {
            const float strength = slider > 1.f ? 1.f : slider;
            return {{{left, -strength}, {right, strength}}, 2};
        }
        return {{{left, 0.f}, {}}, 1};
    }

  private:
    void ReleaseTargets()
    {
        if (right)
            C3D_RenderTargetDelete(right);
        if (left)
            C3D_RenderTargetDelete(left);
        left = right = nullptr;
    }
};
} // namespace TouhouCtr
