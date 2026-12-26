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
and does not let the compiler merge or reorder operations. All recorded races are bit-identical to the original with gcc at `-O0`, `-O1`,
`-O2` and `-O3`, with clang and with the address sanitizer.

What the source of the decompilation doesn't show, because its compiler does it by itself, has to be written down in the port:

- **Order of sums.** Visual C++ chose the order of three and more terms at each place. `Dot` adds x last, `LengthSquared` z last, and there are
  forms like `DotLastY` for the other places. The order comes from the exe.
- **Casts.** The game was built with `/QIfist`: a cast to an integer rounds to the nearest number. The port writes `(int)(Rounded)value`.
- **Sine, cosine, arc tangent.** The x87 gives them with 64 bits and rounds only in the next operation. `Extended` in `port/include/exact.h`
  does the same. A result that the exe stores first is a plain `float`.
- **Constants.** Many are results of a calculation and one bit away from the short number, so the port has the calculation: `1.8f * 1.8f`.
- **Random numbers.** `GetRandomFloat(3)` rounds once, `GetRandomFloat() * 3.0f` would round twice.

| Tool | Finds |
|---|---|
| `tools/fp/x87.py EXE ADDRESS` | the formulas of a function of the exe, with the order of the operations |
| `tools/fp/constants.py EXE FLATOUT` | constants that are slightly off (needs a build with `-O0 -g`) |
| `tools/rounded.py BUILD` | casts without `Rounded` |
| `tools/overlap.py FLATOUT` | globals that are members of another object in the exe |

They are worth running after each sync with the decompilation.

New memory is filled with zeros, because the simulation reads members that were never set (bug 4 in [RETAIL_BUGS.md](RETAIL_BUGS.md)).

## Comparing with the original

`tools/trace` records a race of the original under Wine. The port records the same race with the same variables:

```
FO_SCRIPT=tools/trace/race.lua FO_INPUT=tools/trace/input.txt FO_FRAMETIME=40 FO_STEPS=1600 FO_TRACE=port.bin flatout --data FOLDER_OF_THE_GAME
tools/trace/compare.py original.bin port.bin
```

The game writes into its folder (`Savegame`), so a copy is better for this. `tools/trace/test.sh` does all that for a folder of recordings.

To find where two races part, `tools/trace/watch.py` (port, in gdb) and `FO_WATCH` (original) save the memory behind the arguments of chosen
functions at every call, and `watchdiff.py` shows the first call that differs.

## Compilers

- `wchar_t` has 16 bits (`-fshort-wchar`) and the wide functions of the system have 32, so `compat.h` has its own.
- The game moves objects with strings as plain memory. A string class with a pointer into itself breaks that, therefore the old string of
  libstdc++ is used.
