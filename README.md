# <img src="port/linux/flatout-sdl.png" width="40" alt=""> FlatOut SDL

An SDL3 port of *FlatOut*, the PC game from 2004, based on my decompilation,
[flatout-pc-decomp](https://github.com/Torisutan/flatout-pc-decomp).

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

The whole game runs on 64-bit Linux, on PCs and ARM, and on 64-bit Windows: career, races, derbies, stunts, network games, with keyboard, gamepads and wheels. Splitscreen, which the original
never finished, works too. The physics are bit-identical to the original in all 15 recorded races, derbies and stunts.

**To play:** get the package from the [releases](https://github.com/Torisutan/flatout-pc-sdl/releases) and read [docs/PLAYERS.md](docs/PLAYERS.md), which also has the known problems.

You need your own copy of the game. There are no game files in this repo.

## Pictures

The same moment of the same race. Both sides are drawn by the port: on the left with the settings of the original, in 1024x768, on the right with what the port chooses for a computer with a graphics card, in 1920x1080.

| As in the original | With all options of the port |
|---|---|
| <img src="docs/pictures/forest-original.jpg" alt="A race in the forest, settings of the original"> | <img src="docs/pictures/forest-port.jpg" alt="A race in the forest, all options of the port"> |
| <img src="docs/pictures/start-original.jpg" alt="The start of a race, settings of the original"> | <img src="docs/pictures/start-port.jpg" alt="The start of a race, all options of the port"> |
| <img src="docs/pictures/derby-original.jpg" alt="A derby, settings of the original"> | <img src="docs/pictures/derby-port.jpg" alt="A derby, all options of the port"> |
| <img src="docs/pictures/winter-original.jpg" alt="A race on ice, settings of the original"> | <img src="docs/pictures/winter-port.jpg" alt="A race on ice, all options of the port"> |

New on the right: wide screens, up to four times the draw distance, shadows of everything on everything, light that is added up as light, sunbeams and clouds with a body, real surroundings in the
paint of the cars, mirrors of ice, wet road and water, deep ground with ruts, dirt on the cars, falling snow, brake lamps that light the road, more flying pieces, soft smoke. Rain and another time of day can be
turned on as well. Each one can be switched off, and none of them changes the physics.

### Upcoming: path tracing

A new renderer that's still in the works and not in a release yet. It follows the light through the whole scene: real shadows, light that bounces from one thing to the next, reflections in paint, glass and water, and
smoke, dust and spray that are lit by the sun. It is an extra choice next to the others and needs a graphics card with ray tracing and Vulkan. The pictures are from races as they are driven, in 1920x1080.

| | |
|---|---|
| <img src="docs/pictures/path-forest.jpg" alt="A race in the forest, path tracing"> | <img src="docs/pictures/path-lake.jpg" alt="Through the lake, path tracing"> |
| <img src="docs/pictures/path-derby.jpg" alt="A derby, path tracing"> | <img src="docs/pictures/path-pit.jpg" alt="The start in the gravel pit, path tracing"> |
| <img src="docs/pictures/path-ice.jpg" alt="A race on a frozen lake in the snow, path tracing"> | <img src="docs/pictures/path-racing.jpg" alt="The start on the race track, path tracing"> |
| <img src="docs/pictures/path-rain.jpg" alt="The start in the rain, path tracing"> | <img src="docs/pictures/path-rain-derby.jpg" alt="A derby in the rain in the evening, path tracing"> |

A Radeon RX 9060 XT holds 60 pictures a second at 1920x1080 in whole races, in the forest and in the rain too: the size that is drawn follows the speed of the card, and FSR 3.1 makes the picture sharp again.
On Windows, FSR 4 can be chosen instead, but nobody has tried that on a real Windows PC yet.

## Goals

- Runs natively on other systems than Windows. Linux came first, on PCs and ARM, then Windows; macOS after that. Consoles like the Wii and PSP are planned for later.
- The simulation is bit-identical to v1.1: same input, same race. Video and sound are as close as possible.
- OpenGL first, with rendering, sound, input and files behind interfaces, so that other backends can be added.

## Plan

- [x] Recordings of the original that can be repeated exactly
- [x] 32-bit Linux build that loads a track, without graphics
- [x] Same physics as the original, tested with the recordings
- [x] Rendering with OpenGL, menus and races with the keyboard
- [x] Sound and music
- [x] Gamepads with vibration and their own button symbols in the menus, wheels with force feedback
- [x] Videos
- [x] A choice of language, resolution, antialiasing and sound device at the first start or with `-setup`
- [x] Splitscreen for two to four players, which the original has in its files but never finished
- [x] 64-bit Linux, also on ARM
- [x] 64-bit Windows
- [ ] macOS: builds, starts and has a package, a race on a Mac was not tried yet
- [x] Multiplayer in the local network
- [x] A package for Linux

What is left for the first release is in [docs/RELEASE_0.1.md](docs/RELEASE_0.1.md), what comes later in [docs/ROADMAP.md](docs/ROADMAP.md).

## Building

Needs CMake, Ninja, gcc or clang, and SDL3. The graphics card has to know OpenGL 3.3, or 3.1 with `GL_ARB_sampler_objects` like the Raspberry Pi 4.

```
cmake -B build -G Ninja
ninja -C build
build/flatout --data FOLDER_OF_THE_GAME
```

Without `--data` it looks for the game itself. `tools/package.sh`, `tools/package-windows.sh` and `tools/package-macos.sh` make the packages of the releases, GitHub runs it for every commit. `-DSTRICT=ON` shows all warnings, see
[docs/COMPILER_WARNINGS.md](docs/COMPILER_WARNINGS.md).

On macOS: `brew install cmake ninja sdl3`, then the same.

`-DBUILD_32=ON` builds with 32 bits like the original, which needs SDL3 with 32 bits (`lib32-sdl3` on Arch Linux).

The folder needs the archives of the game, `patch1.bfs` and `flatout.exe` of the patch 1.1, or `flatout.exe` and the folder `data` of the version of GOG. [docs/PORTING.md](docs/PORTING.md) describes how the port works.

The game starts in full screen, `FLATOUT_WINDOW=1` starts it in a window. Alt+Enter switches.

## Testing against the original

`tools/trace` records a race of the original game under Wine. It's a `dinput8.dll` that goes next to `flatout.exe` v1.1 (the exe isn't changed). It gives
the game a fixed clock, starts a race, presses keys from a small script and writes the state of all cars before every 10 ms step of the physics.

| File | |
|---|---|
| `build.sh` | builds the DLL. Needs clang, lld and the headers and import libraries of Visual C++ 7.1 and the Platform SDK |
| `record.sh` | records a race, and its wheels and springs in a second file. Needs Wine, Xvfb and a copy of the game that it may write to |
| `input.txt`, `derby.txt`, `stunt.txt` | the keys: frame, then up to two of `U` `D` `L` `R` `E` `N` `H` (arrows, Enter, nitro, handbrake) |
| `compare.py` | compares two recordings bit by bit and shows the first step that differs |
| `test.sh` | runs all recorded races with the port and compares them |
| `pictures.py` | compares pictures of the original and the port |
| `looks.py` | draws a fixed set of moments with the port, in the original look and with all options in OpenGL and Vulkan, compares them with an older build and prints the times of the graphics card |
| `soundprobe.py` | plays test tones with the sound library of the original and measures levels, panning and pitch |

Two recordings with the same input are identical, also when they start at different times. There are 15 so far: normal races
with eight cars, one of them with 40 ms and with 17 ms per frame, derbies and stunts. Pressing one key a frame later is found at the first step where it matters.

With `FO_SHOTS="5 200"` both the original and the port save the picture at these frames, the port needs `FO_PICTURE=1` for that. In the frames compared
so far, on four tracks and in the menu, about 1% of the pixels or fewer differ by more than 8 of 255, mostly in the leaves of trees. The loading picture has 9%, because it is compressed while loading and
D3DX does that a little differently. The original draws with Wine there.

The mixer follows these measurements: levels and panning of all test tones are the same as in the original, to 1/256. In two races the loudness over time
correlates with 0.997. The original loads in real time while its sound is recorded, so the two can't be compared sample by sample.

Recordings contain data of the game, so they aren't in the repo.

## Bugs of the original

[docs/RETAIL_BUGS.md](docs/RETAIL_BUGS.md) lists the bugs of the original that came up and what the port does about them.
[docs/DECOMP_NOTES.md](docs/DECOMP_NOTES.md) lists what the decompilation missed.

## Syncing with the decompilation

The branch `upstream` is the decompilation, unchanged. It's merged into `main`, and `UPSTREAM` holds the commit that was merged last.

## License

The port layer (`port/`, `tools/`, `docs/`) is under the MIT License. The reconstructed code of the game (`src/`, `include/`) isn't ours to license, see [LICENSE](LICENSE).
Parts of others are in [THIRD_PARTY.md](THIRD_PARTY.md). FlatOut is a trademark of its respective holder. This project isn't affiliated with or endorsed by
Bugbear Entertainment or the game's publishers.
