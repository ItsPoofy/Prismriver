# Setup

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
