# Angland

A Dynamic Island for Hyprland, directed by Ang. One black pill at the top of every monitor that grows into what you
need and shrinks back when you are done. No browser engine, no script runtime, about 35 MB of memory.

> Early work. Things change between commits.

## Build and run
```bash
cmake --preset release-gcc -DCMAKE_INSTALL_PREFIX=$PWD/build/prefix
cmake --build --preset release-gcc && cmake --install build/release-gcc
./build/prefix/bin/angland
```
Needs CMake, a C++23 compiler, PipeWire, FreeType, HarfBuzz, xkbcommon and systemd headers, `vulkan-headers`, and Qt 6.7+
for the settings app only. The design font is Inter (`inter-font`).

## Settings
Run `angland-settings`. Everything is stored in `~/.config/angland/config.json`, which you can also edit by hand.

## Graphics backend
OpenGL ES on NVIDIA, Vulkan on AMD and Intel. Override with `ANGLAND_GFX_BACKEND=gles` or `vulkan`.

## Spotify liked songs (optional)
`angland-spotify-setup` installs a small Spicetify extension; `--remove` takes it out again.

## Credits
Angland is a fork of [Tide Island](https://github.com/enhaoswen/Tide-Island-New) by enhaoswen and its contributors, and
stays under the same license, [GPL-3.0](LICENSE). It also stands on [sokol](https://github.com/floooh/sokol),
[Glaze](https://github.com/stephenberry/glaze) and [stb](https://github.com/nothings/stb). The settings app bundles its
own fonts under the OFL.
