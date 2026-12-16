# Prismriver

Prismriver is a shared sprite rendering framework for Touhou ports on
Nintendo 3DS. It uses [citro3d](https://github.com/devkitPro/citro3d) to
draw batches of textured sprites on the 3DS GPU.

The framework includes a sprite shader, linear fog and tools for aligning
sprites to the pixel grid at different screen scales. Ports can use their
existing Direct3D vertex colors or supply colors in PICA byte order.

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

using Vertex = TouhouCtr::BasicSpriteVertex<float[3], float[2]>;
TouhouCtr::SpritePipeline<Vertex> pipeline;
```

Pass the shader and vertex capacity to `pipeline.Initialize()`. Allow four
vertices per sprite. Call `pipeline.Bind()` before drawing and again after
using citro2d, switching render targets or resuming from an applet.

Once you've set the projection and bound a texture, use
`TouhouCtr::WriteRectangle()` to write each sprite into `pipeline.Arena()`.
Draw the batch with `pipeline.quads.Draw(firstVertex, spriteCount)`.

For a working example, see
[TH06's renderer](https://github.com/ItsPoofy/th06-3ds/blob/main/src/platform/3ds/rendering/CtrRenderer.cpp).

## Contributing

Add rendering code to Prismriver when multiple ports need it. Keep
game-specific behavior in the port's renderer.

## License

[MIT](LICENSE)
