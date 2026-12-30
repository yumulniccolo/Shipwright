# RetroArch Shaders

Ship of Harkinian can run RetroArch *slang* shader presets (`.slangp`) on the game image, using [librashader](https://github.com/SnowflakePowered/librashader).

## Requirements
- The OpenGL renderer (`Settings > Graphics > Renderer API`), with OpenGL 3.3 or later. The DirectX 11 and Metal renderers aren't supported.
- The librashader library, version 0.11 or later (ABI version 2). It isn't bundled with the game.

## Setup
1. Get librashader from its [releases](https://github.com/SnowflakePowered/librashader/releases) (Windows, macOS), your [Linux distribution's repository](https://software.opensuse.org//download.html?project=home%3Achyyran%3Alibrashader&package=librashader), or by building it from source.
2. If it isn't installed system-wide, put `librashader.dll`, `librashader.dylib` or `librashader.so` in the game's data folder, next to `shipofharkinian.json`.
3. Put shaders in the `shaders` folder in the same place. The official collection is [libretro/slang-shaders](https://github.com/libretro/slang-shaders). Keep its folder structure intact, because presets refer to other files by relative path.
4. In game, open `Settings > Shaders`, pick a preset and turn on `Enable Shaders`.

## Tips
- CRT shaders draw one scanline per line of the game image. Set `Game Resolution` to a 240p option, or the scanlines will be too fine to see.
- Parameter changes are saved separately for each preset.
- The game pauses while a preset compiles. Large presets can take a while the first time.
- The legacy `.glslp` and `.cgp` formats aren't supported.
- `mipmap_input` has no effect on the first pass of a preset, because the game image has no mipmaps.
