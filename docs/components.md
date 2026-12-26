# Components

## Gameplay objects

- [`ActiveSlots`](../include/touhou_ctr/ActiveSlots.hpp): tracks which pool
  slots may be live and visits them in slot order when allocation wraps.
- [`LayeredSlots`](../include/touhou_ctr/LayeredSlots.hpp): keeps objects in
  fixed draw layers, in pool order within each layer.
- [`CollisionBounds`](../include/touhou_ctr/CollisionBounds.hpp): sorts
  objects into horizontal bands so a collision query tests only nearby
  objects.
- [`OrderedRegionGrid`](../include/touhou_ctr/OrderedRegionGrid.hpp): keeps broad-phase candidates in slot order, including offscreen queries.
- [`Animation`](../include/touhou_ctr/Animation.hpp): `TickAnimation` steps
  an animation script each frame and calls the game's decoder for each
  command.
- [`Danmaku`](../include/touhou_ctr/Danmaku.hpp): groups adjacent bullets
  that share a material into one draw and culls bullets outside the viewport.
- [`SpriteRun`](../include/touhou_ctr/SpriteRun.hpp): writes vertices for
  runs of repeated and rotated bullet sprites.
- [`LaserGeometry`](../include/touhou_ctr/LaserGeometry.hpp): positions laser
  bodies and their start flares.

## Stages and rendering

- [`StageLayers`](../include/touhou_ctr/StageLayers.hpp): packs static stage
  objects into one array, grouped by layer in file order.
- [`StageVisibility`](../include/touhou_ctr/StageVisibility.hpp): culls stage
  objects against the camera frustum and projects billboards.
- [`Perspective`](../include/touhou_ctr/Perspective.hpp): builds perspective
  projection matrices.
- [`SpritePipeline`](../include/touhou_ctr/SpritePipeline.hpp): loads the
  sprite shader and allocates the vertex arena. See
  [Drawing sprites](drawing-sprites.md).
- [`QuadBatch`](../include/touhou_ctr/QuadBatch.hpp): draws quads from the
  vertex arena.
- [`ScreenBatch`](../include/touhou_ctr/ScreenBatch.hpp): draws menus,
  portraits, HUDs and transitions on both screens. See
  [Screens](screens.md).
- [`TopScreenOutput`](../include/touhou_ctr/TopScreenOutput.hpp): creates
  top-screen targets for mono, stereo 3D and wide mode.

- [`TiledTexture`](../include/touhou_ctr/TiledTexture.hpp): packs complete
  CPU-generated images into level-zero PICA textures with `WriteTiledImage`.
  Flush the texture before drawing; keep static assets on the offline path.

- [`RotationCache`](../include/touhou_ctr/RotationCache.hpp): caches a port's
  sine/cosine results by exact angle and arithmetic mode.

## Frames and debugging

- [`FrameSteps`](../include/touhou_ctr/FrameSteps.hpp): decides how many game
  updates run before each displayed frame, including replay speed and
  catch-up.
- [`FrameLifecycle`](../include/touhou_ctr/FrameLifecycle.hpp): begins and
  submits citro3d frames and waits for VBlank. It prepares rendering for
  sleep and the HOME Menu.
- [`Log`](../include/touhou_ctr/Log.hpp): writes `debug.log` to the SD card.
- [`Profiler`](../include/touhou_ctr/Profiler.hpp): writes `performance.log`
  to the SD card.

See [Debug log and profiler](debugging.md).
