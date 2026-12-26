# How the port works

## Folders

| Folder | Content |
|---|---|
| `src`, `include` | The game from the decompilation, changed as little as possible, so that later versions can be merged (branch `upstream`) |
| `port/include` | Headers with the names of Windows, Direct3D 9, DirectInput 8 and Winsock, only what the game uses. `compat.h` comes in front of every file of the game |
| `port/src` | What stands behind those names. A renderer is a class behind the interfaces of `d3d9.h` |
| `port/game` | Parts of the port that know the classes of the game: `Replay.cpp`, `Missing.cpp` |
| `third_party` | Lua and zlib in the versions of the exe |

Two scripts of the game are in `flatout.exe` and not in the archives. The port reads them from the exe of the player.

## Numbers

The original sets the x87 to single precision, so every operation is rounded to 24 bits. The port calculates with SSE in single precision
and does not let the compiler merge or reorder operations. The same race is bit-identical with gcc at `-O0`, `-O1`, `-O2` and `-O3` and
with clang.

New memory is filled with zeros, because the simulation reads members that were never set (bug 4 in [RETAIL_BUGS.md](RETAIL_BUGS.md)).

## Comparing with the original

`tools/trace` records a race of the original under Wine. The port records the same race with the same variables:

```
FO_SCRIPT=tools/trace/race.lua FO_INPUT=tools/trace/input.txt FO_FRAMETIME=40 FO_STEPS=1600 FO_TRACE=port.bin flatout --data FOLDER_OF_THE_GAME
tools/trace/compare.py original.bin port.bin
```

The game writes into its folder (`Savegame`), so a copy is better for this.

## Compilers

- `wchar_t` has 16 bits (`-fshort-wchar`) and the wide functions of the system have 32, so `compat.h` has its own.
- The game moves objects with strings as plain memory. A string class with a pointer into itself breaks that, therefore the old string of
  libstdc++ is used.
