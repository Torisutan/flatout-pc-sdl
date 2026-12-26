# FlatOut SDL

An SDL3 port of *FlatOut*, the PC game from 2004, based on my decompilation,
[flatout-pc-decomp](https://github.com/Torisutan/flatout-pc-decomp).

**Not playable yet.** The game builds for 32-bit Linux, starts, loads a track and runs a race on its own, but there is no picture, sound or input so far.
Its physics are close to those of the original, not identical yet.

You need your own copy of the game. There are no game files in this repo.

## Goals

- Runs natively on other systems than Windows. Linux comes first; Windows, macOS and ARM after that. Consoles like the Wii and PSP are planned for later.
- The simulation is bit-identical to v1.1: same input, same race. Video and sound are as close as possible.
- OpenGL first, with rendering, sound, input and files behind interfaces, so that other backends can be added.

## Plan

- [x] Recordings of the original that can be repeated exactly
- [x] 32-bit Linux build that loads a track, without graphics
- [ ] Same physics as the original, tested with the recordings
- [ ] Playable: rendering, input, sound, menus, saves, videos
- [ ] 64-bit, Windows, macOS, ARM
- [ ] Multiplayer and releases

## Building

Needs CMake, Ninja and gcc or clang with the 32-bit libraries.

```
cmake -B build -G Ninja
ninja -C build
build/flatout --data FOLDER_OF_THE_GAME
```

The folder needs the archives of the game, `patch1.bfs` and `flatout.exe` of the patch 1.1. [docs/PORTING.md](docs/PORTING.md) describes how the port works.

## Testing against the original

`tools/trace` records a race of the original game under Wine. It's a `dinput8.dll` that goes next to `flatout.exe` v1.1 (the exe isn't changed). It gives
the game a fixed clock, starts a race, presses keys from a small script and writes the state of all cars before every 10 ms step of the physics.

| File | |
|---|---|
| `build.sh` | builds the DLL. Needs clang, lld and the headers and import libraries of Visual C++ 7.1 and the Platform SDK |
| `record.sh` | records a race. Needs Wine, Xvfb and a copy of the game that it may write to |
| `input.txt` | the keys: frame, then up to two of `U` `D` `L` `R` `E` (arrows, Enter) |
| `compare.py` | compares two recordings bit by bit and shows the first step that differs |

Two recordings with the same input are identical, also when they start at different times (1,600 steps with 40 ms frames and 1,100 with 17 ms frames, one
track so far). Pressing one key a frame later is found at the first step where it matters.

Recordings contain data of the game, so they aren't in the repo.

## Bugs of the original

[docs/RETAIL_BUGS.md](docs/RETAIL_BUGS.md) lists the bugs of the original that came up and what the port does about them.
[docs/DECOMP_NOTES.md](docs/DECOMP_NOTES.md) lists what the decompilation missed.

## Syncing with the decompilation

The branch `upstream` is the decompilation, unchanged. It's merged into `main`, and `UPSTREAM` holds the commit that was merged last.

## License

See [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md). FlatOut is a trademark of its respective holder. This project isn't affiliated with or endorsed by
Bugbear Entertainment or the game's publishers.
