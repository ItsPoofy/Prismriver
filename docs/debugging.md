# Debug log and profiler

## Debug log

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

## Profiler

The profiler writes `performance.log` every two seconds. Each report lists
CPU time per frame stage and per chain callback (the game's update and draw
callbacks). A table gives each draw callback's CPU time, GPU time, draws,
vertices and texture binds. Emulators don't report GPU time.

Pass the game's callback names to `TouhouCtr::Profiler::Configure()` at
startup. Wrap each chain callback in `Profiler::CallbackScope` and each
frame stage in `Profiler::Scope`. `FrameLifecycle` times GPU work and logs
GPU starts, submissions and HOME Menu events.
