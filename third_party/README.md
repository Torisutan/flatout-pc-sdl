# Libraries

The versions that are in `flatout.exe`, because scripts, archives and rounding depend on them.

| Folder | Version | Changes |
|---|---|---|
| `lua-5.0.2` | Lua 5.0.2, MIT licence | Those of the game, found in the exe: numbers are `float` (set in `CMakeLists.txt`), `LUA_MINSTACK` is 500 (`include/lua.h`, 0x50ff50), a line that starts with `#` is a comment (`src/llex.c`, 0x51c73e). Ours: two macros convert pointers without looking into NULL (`src/lobject.h`, `src/lstate.h`). `lmem.c` is replaced by `src/lmem.c`, `lmathlib.c` by `src/LuaMath.cpp` |
| `zlib-1.1.4` | zlib 1.1.4, zlib licence | none |
| `stb` | `stb_vorbis.c` 1.25 from commit 2186693 of nothings/stb, public domain or MIT licence | none. It is not in the original, which plays the music with FMOD |

`vulkan` has the headers `vulkan_core.h`, `vk_platform.h` and those that they include of the Vulkan-Headers 1.4.370 by the Khronos Group (Apache 2.0 or MIT licence, used here under the second), unchanged. No library is linked: the functions are looked up at the start.

`monocypher` has `monocypher.c` and `monocypher.h` of Monocypher 4.0.3 (https://monocypher.org, sha256 of the archive a7cbae546fbdc489bca632c3747e1ceb8ca3d4bd39e2706a0916f28ccd280e50, 2-clause BSD licence or CC0), unchanged.

`theora` is the decoder of libtheora 1.2.0 (https://downloads.xiph.org/releases/theora/, sha256 of the archive 279327339903b544c28a92aeada7d0dcfd0397b59c2f368cc698ac56f515906e):
the files of `lib` that decoding needs, unchanged and without the code for single processors. `include/ogg/ogg.h` is ours and only has the types that it takes from libogg.

`fsr3` has the shaders of the FSR 3.1.4 upscaler from the FidelityFX SDK 1.1.4 by AMD (https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK, tag v1.1.4, MIT licence): the files of `sdk/include/FidelityFX/gpu` and
`sdk/src/backends/vk/shaders/fsr3upscaler` that they need, unchanged. `tools/shaders.sh` corrects one format in its own copy and makes `port/src/FsrShaders.h`, `port/src/Upscaler.cpp` runs them.

`fsr4` has three headers of the FSR SDK 2.4.0 (same address, tag v2.4.0, MIT licence), unchanged. FSR 4 itself is no source: `tools/package-windows.sh` puts AMD's finished library into the package for Windows, and `port/src/Fsr4.cpp` loads it when it is chosen.
