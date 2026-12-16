# touhou-3ds-renderer

Sprite rendering core for the Touhou ports on Nintendo 3DS. The ports use it
as a Git submodule. Each game maps its own graphics interface, textures and
screen layout onto `SpritePipeline`.

| Header | Contents |
| --- | --- |
| `SpritePipeline.hpp` | Sprite shader program, vertex arena, per-frame rebinding and clip-row loading |
| `SpriteVertex.hpp` | 24-byte vertex template, `WriteRectangle`, `SwapRedBlue` |
| `QuadBatch.hpp` | Indexed quad drawing from the linear vertex arena, vertex buffer binding |
| `StateCache.hpp` | Skips citro3d state calls whose values have not changed |
| `FogTable.hpp` | Linear fog lookup tables, with the last four kept |
| `SceneRaster.hpp` | Viewport scaling to whole pixels with fractional clip-space placement |
| `PixelMath.hpp` | `RoundPixel` (`rintf`), `RoundHalfUp` (`floorf(x + 0.5f)`), cached `sinf`/`cosf`, `PixelGrid` for scaled layouts |
| `TiledTexture.hpp` | Morton texel offsets and RGBA tile row writes |

`PixelMath.hpp` returns the same bits as the libm calls it replaces, for every
binary32 input.

## Use

```cmake
add_subdirectory(external/touhou-3ds-renderer)
touhou_ctr_add_sprite_shader(th06 COLOR rgba)
```

`touhou_ctr_add_sprite_shader` assembles the sprite vertex shader with picasso
and links the headers. Include `<touhou_ctr/sprite_shader.hpp>` for the
`touhou_ctr_sprite_shader` byte array. Pick `COLOR` from the vertex color
layout:

- `rgba`: colors are already in PICA byte order.
- `bgra`: colors are D3D ARGB words, and the shader swaps red and blue.

The shader takes `clipRows[4]` and `textureRows[2]` as float uniforms.

## Adding features

Add code here when more than one game needs it. Behavior specific to one game
stays in that game's renderer.

## License

MIT. See [LICENSE](LICENSE).
