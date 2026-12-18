# Screens

## Drawing both screens

Draw both screens after the world pass. Create the targets once with
`TouhouCtr::CreateScreenTarget(GFX_TOP)` and
`TouhouCtr::CreateScreenTarget(GFX_BOTTOM)`. If you used `COLOR bgra`, set
the second `ScreenBatch` template argument to `true`. Changing targets
flushes pending sprites. The batch submits its sprites when it goes out of
scope, so close that scope before submitting the frame. The example uses
`Vertex` and `pipeline` from [Drawing sprites](drawing-sprites.md).

```cpp
#include <touhou_ctr/ScreenBatch.hpp>
#include <touhou_ctr/ScreenTarget.hpp>

void DrawScreens(C3D_RenderTarget *top, C3D_RenderTarget *bottom,
                 TouhouCtr::ScreenImage scene)
{
    using Screen = TouhouCtr::ScreenBatch<Vertex, false>;
    Screen batch(pipeline);
    Screen::Begin(top);
    Screen::Blit(scene, 0, 0);
    Screen::Begin(bottom);
    Screen::Solid(0, 0, 0, 320, 240, TouhouCtr::Rgba(12, 16, 32, 255));
}
```

## Top-screen display modes

For stereo 3D or wide mode, create the top-screen targets with one
`TopScreenOutput`. Keep `CreateScreenTarget(GFX_BOTTOM)` for the bottom
screen. Call `Configure()` between frames with `TopScreenMode::Mono`,
`Stereo` or `Wide`, then read `Mode()` for the active mode. Consoles without the requested mode fall back to mono.

Each frame, update the game once, then draw the scene to each view from
`top.Views()`. With the 3D slider down, `Views()` returns one centered
view. For layers with depth, pass a centered citro3d perspective matrix to
`view.Perspective()`. Choose the layers, eye separation and convergence
distance in your port.

```cpp
#include <touhou_ctr/TopScreenOutput.hpp>

TouhouCtr::TopScreenOutput top;
top.Configure(TouhouCtr::TopScreenMode::Stereo);

// Each rendered frame
for (const TouhouCtr::TopScreenView &view : top.Views())
{
    C3D_Mtx projection = view.Perspective(centered, separation, convergence);
    // Draw the scene to view.target. Draw flat overlays at the same
    // coordinates for both eyes.
}
// Draw the bottom screen once.
```

In wide mode, the top target is 800 by 240 pixels.
`ScreenBatch::Begin(target)` keeps the 400-by-240 layout and draws each
logical pixel across two columns. `ScreenBatch::BeginNative(target)` uses x
coordinates from 0 to 799, so art drawn at its original size appears at half
width.

Call `top.Shutdown()` before `C3D_Fini()` if `top` is still in scope.
