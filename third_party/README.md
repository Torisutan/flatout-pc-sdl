# Libraries

The versions that are in `flatout.exe`, because scripts, archives and rounding depend on them.

| Folder | Version | Changes |
|---|---|---|
| `lua-5.0.2` | Lua 5.0.2, MIT licence | Those of the game, found in the exe: numbers are `float` (set in `CMakeLists.txt`), `LUA_MINSTACK` is 500 (`include/lua.h`, 0x50ff50), a line that starts with `#` is a comment (`src/llex.c`, 0x51c73e). Ours: two macros convert pointers without looking into NULL (`src/lobject.h`, `src/lstate.h`). `lmem.c` is replaced by `src/lmem.c`, `lmathlib.c` by `src/LuaMath.cpp` |
| `zlib-1.1.4` | zlib 1.1.4, zlib licence | none |
| `meshoptimizer` | 1.3, MIT licence | none, only the files that are needed to simplify models. It is not in the original, `--psp-data` uses it on a PC |
| `stb` | `stb_vorbis.c` 1.25 from commit 2186693 of nothings/stb, public domain or MIT licence | none. It is not in the original, which plays the music with FMOD |

`theora` is the decoder of libtheora 1.2.0 (https://downloads.xiph.org/releases/theora/, sha256 of the archive 279327339903b544c28a92aeada7d0dcfd0397b59c2f368cc698ac56f515906e):
the files of `lib` that decoding needs, unchanged and without the code for single processors. `include/ogg/ogg.h` is ours and only has the types that it takes from libogg.
