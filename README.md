# Prismriver

Prismriver is a shared C++20 game engine for Nintendo 3DS, used in Touhou
ports. It updates bullets and effects, renders stages, composes both screens
with [citro3d](https://github.com/devkitPro/citro3d) and profiles frames.

## Documentation

- [Setup](docs/setup.md): requirements, the submodule and the sprite shader.
- [Drawing sprites](docs/drawing-sprites.md): the sprite pipeline and the
  per-frame draw calls.
- [Screens](docs/screens.md): drawing both screens, stereo 3D and wide mode.
- [Components](docs/components.md): each header, grouped by category.
- [Debug log and profiler](docs/debugging.md): log categories and
  performance reports.

## Contributing

Share code that multiple ports can use. Implement game rules, replay
formats and script commands in each port.

## License

[MIT](LICENSE)
