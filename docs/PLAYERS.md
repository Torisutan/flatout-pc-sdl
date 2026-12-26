# FlatOut SDL

*FlatOut* from 2004 as a native program for Linux and Windows, both with 64 bits. The races are calculated bit by bit as in version 1.1 of the original.
Source, news and bug reports: https://github.com/Torisutan/flatout-pc-sdl

**You need your own copy of the game.** Nothing of it is in this package.

## What you need

- Linux with 64 bits (x86-64 or ARM), glibc 2.34 or newer: Ubuntu 22.04, Debian 12, Fedora 36, SteamOS 3 and everything after them. Or Windows 10 or 11 with 64 bits
- Graphics with OpenGL 3.3, or 3.1 with `GL_ARB_sampler_objects`, like the Raspberry Pi 4
- The files of the game with the patch 1.1

## Starting

1. Install the game. The one on Steam works. Steam on Linux only downloads it when Proton is turned on for it (Properties, Compatibility).
2. The game on Steam is version 1.0. Put the files of the patch 1.1 into its folder: `patch1.bfs`, `patch.ini` and its `flatout.exe`. Copies from a disc need the patch as well.
3. Start it: the `.AppImage` after making it executable, `./flatout-sdl` of the archive, or `flatout-sdl.exe` on Windows after unpacking everything. It looks for the game in the current folder, next to itself and in the folders of Steam. If it finds nothing, it asks for the folder. `--data FOLDER` names it directly.
4. The first start asks for language, resolution and sound. `./flatout-sdl -setup` shows this window again.

Saved games, options and pictures are in `~/.local/share/flatout-sdl`, on Windows in `%APPDATA%\flatout-sdl`. Saved games that are in the folder of the game are copied there at the first start, the
folder of the game itself is never changed. Both programs read each other's saved games.

With [RecompLauncher](https://recomplauncher.com) choose the folder of the game in its setup. Saved games are then in the folder `recompdata` that it makes.

## Keys

| | |
|---|---|
| Alt+Enter | full screen or window. `FLATOUT_WINDOW=1` starts in a window |
| F12 | saves a picture, in a race |
| Arrows, space, Ctrl | drive, handbrake, nitro. The rest and gamepads can be set in the options |

## Frame rate

A race is drawn as often as the screen can show it, also with more than 100 Hz. The driving itself is calculated in the same steps as in the original and does not change.
The input still arrives earlier on the screen than in the original. Start with `FLATOUT_SMOOTH=0` in the environment for the shortest way, the picture is less even then.

`FLATOUT_DISTANCE=2` lets you see trees, plants and small things from twice the distance (0.25 to 4). It needs more computing power, 1 is the original.

## Widescreen

The settings (`-setup`) have wide sizes such as 1920 x 1080. The view gets wider and nothing is stretched. The films and a few pictures are 4:3 and keep their shape.
Choose 1440 x 1080 or another size of 4:3 for the picture of the original.

## Splitscreen

The original has it in its files, but not in the menu of the PC. Here it is under Multiplayer. Each player drives with the device that chooses their car. When both use
the keyboard, the first one keeps the keys of the options and the second one has:

| | Usual | If the first player drives with W, A, S, D |
|---|---|---|
| Accelerate, brake, steer | W, S, A, D | arrows |
| Handbrake | Shift | Delete |
| Nitro | Q | End |
| Camera | E | Page up |
| Look back | X | Page down |
| Back to the track | T | Home |
| Gears down, up | 1, 2 | Numpad 1, 2 |

## Network games

Games in the local network work, also together with the original version 1.1 (tested with Wine). The search for games on the internet does not, because its service was switched off.

## Known problems

- More options for the graphics are planned for later versions.
- On a gamepad the prompts still show Enter and Esc.
- The version for Windows is new. All recorded races are the same there, but sound, gamepads and network games were only tried with Wine or not at all.
- Not tested yet: two real gamepads in splitscreen, more than two players in a network game, more than one screen, a real steering wheel.
- On a Raspberry Pi 4 a race has about 25 frames per second.

If something goes wrong, start the program in a terminal and add what it writes to the bug report.

FlatOut is a trademark of its respective holder. This project isn't affiliated with or endorsed by Bugbear Entertainment or the game's publishers.
