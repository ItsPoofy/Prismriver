# Prismriver

Prismriver is a shared C++20 game engine for Touhou ports on Nintendo 3DS.
[Touhou 6](https://github.com/ItsPoofy/th06-3ds) and
[Touhou 7](https://github.com/ItsPoofy/th07-3ds) use it for bullet and
effect updates, stage rendering, screen composition and profiling.

## Engine components

- `ActiveSlots` and `LayeredSlots` track live objects and preserve iteration
  order when a game reuses slots. `CollisionBounds` rejects distant objects
  before the game runs its collision tests.
- `Animation` advances waiting and stopped sprites. Each game interprets
  its own animation commands and controls its timers.
- `Danmaku`, `SpriteRun` and `LaserGeometry` build ordered batches of
  bullets, items and lasers. `StageLayers`, `StageVisibility` and
  `Perspective` organize stage objects and project them into the playfield.
- `ScreenBatch` draws menus, portraits, HUDs and transitions on both screens
  through [citro3d](https://github.com/devkitPro/citro3d).
- `FrameSteps` schedules simulation updates. `FrameLifecycle` coordinates
  GPU submission, display transfers, sleep and resume.

## Setup

Prismriver requires devkitARM with C++20 support, citro3d, picasso,
CMake 3.20 or later and Python 3.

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

Use `COLOR rgba` for PICA byte order or `COLOR bgra` for Direct3D ARGB
values. CMake runs picasso to assemble the selected shader and embeds it
in `<touhou_ctr/sprite_shader.hpp>`.

## Usage

Define a sprite vertex with three position coordinates, two texture
coordinates and a 32-bit color.

```cpp
#include <touhou_ctr/SpritePipeline.hpp>
#include <touhou_ctr/sprite_shader.hpp>

struct Position { float x, y, z; };
struct UV { float x, y; };
using Vertex = TouhouCtr::BasicSpriteVertex<Position, UV>;
TouhouCtr::SpritePipeline<Vertex> pipeline;
```

Pass the shader, its byte length and the world vertex capacity to
`pipeline.Initialize()`. The optional fourth argument reserves additional
vertices for screen composition. Allow four vertices per sprite.

After the GPU finishes reading the previous frame, call
`pipeline.ResetArena()` and `pipeline.Bind()`. Set the projection and bind
a texture. Reserve space with `pipeline.Reserve()`, check the returned
pointer and write sprites with `TouhouCtr::WriteRectangle()`. Submit each
batch with `pipeline.quads.Draw(firstVertex, spriteCount)`.

Draw both screens after the world pass. The example uses RGBA colors
and two targets from `TouhouCtr::CreateScreenTarget()`. A target change
flushes pending sprites. End the batch before submitting the frame.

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

## Debug log and profiler

Call `TouhouCtr::Log::Initialize()` with the game's SD card folder at
startup. It writes `debug.log` there and keeps the previous run's log as
`debug.previous.log`. Write lines through a category, for example
`TouhouCtr::Log::Texture("move %ux%u to VRAM", width, height)`.

Errors and startup messages are enabled by default. To enable more
categories, list their names in `logging.cfg` in the same folder or write
`all`. For example, the following line enables profiling and detailed logs.

```text
lifecycle scene frame gpu texture memory audio input replay timing perf
```

`perf` starts the profiler. It writes `performance.log` every two seconds
with CPU time per frame stage and chain callback, and a table of each draw
callback's CPU time, GPU time, draws, vertices and texture binds. Pass the
game's callback names to `TouhouCtr::Profiler::Configure()`, then wrap
chain callbacks in `Profiler::CallbackScope` and frame stages in
`Profiler::Scope`. `FrameLifecycle` times GPU work and logs GPU starts,
submissions and HOME Menu events.

## Contributing

Share code that multiple ports can use. Implement game rules, replay
formats and script commands in each port.

## License

[MIT](LICENSE)
