# Prismriver

Prismriver is a shared C++20 game engine for Nintendo 3DS, used in Touhou
ports. It covers bullet and effect updates, stage rendering, screen
composition through [citro3d](https://github.com/devkitPro/citro3d) and
profiling.

## Engine components

- [`ActiveSlots`](include/touhou_ctr/ActiveSlots.hpp): tracks which pool
  slots may be live and visits them in slot order when allocation wraps.
- [`LayeredSlots`](include/touhou_ctr/LayeredSlots.hpp): keeps objects in
  fixed draw layers, in pool order within each layer.
- [`CollisionBounds`](include/touhou_ctr/CollisionBounds.hpp): sorts objects
  into horizontal bands so a collision query tests only nearby objects.
- [`Animation`](include/touhou_ctr/Animation.hpp): `TickAnimation` steps an
  animation script each frame and calls the game's decoder for each command.
- [`Danmaku`](include/touhou_ctr/Danmaku.hpp): groups adjacent bullets that
  share a material into one draw and culls bullets outside the viewport.
- [`SpriteRun`](include/touhou_ctr/SpriteRun.hpp): writes vertices for runs
  of repeated and rotated bullet sprites.
- [`LaserGeometry`](include/touhou_ctr/LaserGeometry.hpp): positions laser
  bodies and their start flares.
- [`StageLayers`](include/touhou_ctr/StageLayers.hpp): packs static stage
  objects into one array, grouped by layer in file order.
- [`StageVisibility`](include/touhou_ctr/StageVisibility.hpp): culls stage
  objects against the camera frustum and projects billboards.
- [`Perspective`](include/touhou_ctr/Perspective.hpp): builds perspective
  projection matrices.
- [`SpritePipeline`](include/touhou_ctr/SpritePipeline.hpp): loads the sprite
  shader and allocates the vertex arena.
- [`QuadBatch`](include/touhou_ctr/QuadBatch.hpp): draws quads from the
  vertex arena.
- [`ScreenBatch`](include/touhou_ctr/ScreenBatch.hpp): draws menus,
  portraits, HUDs and transitions on both screens.
- [`TopScreenOutput`](include/touhou_ctr/TopScreenOutput.hpp): creates
  top-screen targets for mono, stereo 3D and wide mode.
- [`FrameSteps`](include/touhou_ctr/FrameSteps.hpp): decides how many game
  updates run before each displayed frame, including replay speed and
  catch-up.
- [`FrameLifecycle`](include/touhou_ctr/FrameLifecycle.hpp): begins and
  submits citro3d frames, waits for VBlank and prepares for sleep and the
  HOME Menu.
- [`Log`](include/touhou_ctr/Log.hpp) and
  [`Profiler`](include/touhou_ctr/Profiler.hpp): write `debug.log` and
  `performance.log` to the SD card.

## Setup

Prismriver requires
[devkitARM](https://devkitpro.org/wiki/Getting_Started) with C++20 support,
citro3d, picasso, CMake 3.20 or later and Python 3.

Add the submodule from your port's root directory.

```sh
git submodule add https://github.com/ItsPoofy/Prismriver.git external/Prismriver
```

Add the following lines after defining your game target in `CMakeLists.txt`.
Replace `th06` with your target name.

```cmake
add_subdirectory(external/Prismriver)
touhou_ctr_add_sprite_shader(th06 COLOR rgba)
```

For colors in PICA byte order, use `COLOR rgba`. For Direct3D ARGB colors,
use `COLOR bgra`. CMake runs picasso to assemble the selected shader and
embeds it in `<touhou_ctr/sprite_shader.hpp>` as the
`touhou_ctr_sprite_shader` byte array.

## Drawing sprites

Define a sprite vertex from your position and texture coordinate types.
`BasicSpriteVertex` adds a 32-bit color.

```cpp
#include <touhou_ctr/SpritePipeline.hpp>
#include <touhou_ctr/sprite_shader.hpp>

struct Position { float x, y, z; };
struct UV { float x, y; };
using Vertex = TouhouCtr::BasicSpriteVertex<Position, UV>;
TouhouCtr::SpritePipeline<Vertex> pipeline;
```

Initialize the pipeline once with the shader array and the world vertex
capacity. Allow four vertices per sprite. The optional fourth argument
reserves vertices for screen composition. Start each frame after
`FrameLifecycle::Begin()` returns `true`, which waits for the GPU to finish
the previous frame. `Reserve()` returns `nullptr` when the arena is full.

```cpp
// At startup
pipeline.Initialize(touhou_ctr_sprite_shader, sizeof(touhou_ctr_sprite_shader),
                    4 * maxWorldSprites, 4 * maxScreenSprites);

// Each frame
pipeline.ResetArena();
C3D_FrameDrawOn(sceneTarget);
pipeline.Bind();
// Set the projection with pipeline.SetClip().
pipeline.state.SetTexture(&texture);
if (Vertex *out = pipeline.Reserve(4))
{
    TouhouCtr::WriteRectangle(out, left, right, top, bottom, z, u0, v0, u1, v1, color);
    pipeline.quads.Draw(unsigned(out - pipeline.Arena()), 1);
}
```

To draw several sprites in one call, reserve four vertices per sprite and
pass the sprite count to `pipeline.quads.Draw()`.

## Drawing both screens

Draw both screens after the world pass. Create the targets once with
`TouhouCtr::CreateScreenTarget(GFX_TOP)` and
`TouhouCtr::CreateScreenTarget(GFX_BOTTOM)`. If you used `COLOR bgra`, set
the second `ScreenBatch` template argument to `true`. Changing targets
flushes pending sprites. The batch submits its sprites when it goes out of
scope, so close that scope before submitting the frame.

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

For a working example, see
[TH06's renderer](https://github.com/ItsPoofy/th06-3ds/blob/main/src/platform/3ds/rendering/CtrRenderer.cpp).

## Top-screen display modes

Create one `TopScreenOutput` for the top screen and create the bottom target
with `CreateScreenTarget(GFX_BOTTOM)`. Call `Configure()` between frames
with `TopScreenMode::Mono`, `Stereo` or `Wide`, then read `Mode()` for the
active mode. Consoles without the requested mode fall back to mono.

Update the game once per rendered frame, then draw the scene to each view
from `top.Views()`. With the 3D slider down, `Views()` returns one centered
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

## Debug log and profiler

Call `TouhouCtr::Log::Initialize()` with the game's SD card folder at
startup. It writes `debug.log` there and keeps the previous run's log as
`debug.previous.log`. Write lines through a category, for example
`TouhouCtr::Log::Texture("move %ux%u to VRAM", width, height)`.

Errors and startup messages are enabled by default. To enable more
categories, list their names in `logging.cfg` in the same folder, or write
`all`. The categories are `lifecycle`, `scene`, `frame`, `gpu`, `texture`,
`memory`, `audio`, `input`, `replay` and `timing`. Add `perf` to start the
profiler. For example, this line enables texture and memory logs and the
profiler:

```text
texture memory perf
```

The profiler writes `performance.log` every two seconds. Each report lists
CPU time per frame stage and per chain callback (the game's update and draw
callbacks). A table gives each draw callback's CPU time, GPU time, draws,
vertices and texture binds. Emulators don't report GPU time.

Pass the game's callback names to `TouhouCtr::Profiler::Configure()` at
startup. Wrap each chain callback in `Profiler::CallbackScope` and each
frame stage in `Profiler::Scope`. `FrameLifecycle` times GPU work and logs
GPU starts, submissions and HOME Menu events.

## Contributing

Share code that multiple ports can use. Implement game rules, replay
formats and script commands in each port.

## License

[MIT](LICENSE)
