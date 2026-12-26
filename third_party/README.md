# Libraries

The versions that are in `flatout.exe`, because scripts, archives and rounding depend on them.

| Folder | Version | Changes |
|---|---|---|
| `lua-5.0.2` | Lua 5.0.2, MIT licence | Those of the game, found in the exe: numbers are `float` (set in `CMakeLists.txt`), `LUA_MINSTACK` is 500 (`include/lua.h`, 0x50ff50), a line that starts with `#` is a comment (`src/llex.c`, 0x51c73e). `lmem.c` is replaced by `src/lmem.c`, `lmathlib.c` by `src/LuaMath.cpp` |
| `zlib-1.1.4` | zlib 1.1.4, zlib licence | none |
| `stb` | `stb_vorbis.c` 1.25 from commit 2186693 of nothings/stb, public domain or MIT licence | none. It is not in the original, which plays the music with FMOD |
