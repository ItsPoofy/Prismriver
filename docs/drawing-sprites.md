# Drawing sprites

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

For a working example, see
[TH06's renderer](https://github.com/ItsPoofy/th06-3ds/blob/main/src/platform/3ds/rendering/CtrRenderer.cpp).
