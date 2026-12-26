# The way to 0.1: 64-bit Linux

Every item is ticked with a note on what was checked. For all of them: `tools/trace/test.sh` stays bit-identical, with gcc and clang.

## The game
- [x] Gamepads and wheels, with force feedback, through the game's own controller settings
  - Checked with a virtual gamepad and a virtual wheel (uinput), 32-bit: menus, choice of the controller, saved bindings, races, pause; vibration when hitting a wall; the wheel gets constant force, spring, damper and hits; pulling the gamepad out and in during a race
  - Not checked: real devices, two at once, binding an action to another button
- [x] Intro videos
  - Checked, 32-bit: all frames of the five films against ffmpeg (at most 3 of 255 apart); the logo of nvidia on the screen against the original in Wine (at most 4 of 255); the sound of two films against the original's (same volume); speed; skipping with Return
- [x] A choice of resolution, sound and language, as the original has a dialog for them
  - Checked, 32-bit: first start without settings, with keyboard and mouse; language of the desktop (French); switching the language; no sound; antialiasing in a race; settings are kept after a restart; `-setup` only shows the dialog
  - Not checked: a gamepad in the dialog, a real second sound device
- [x] Window: Alt+Enter, minimise, losing the focus, closing it, leaving the game from the menu
  - Checked, 32-bit under X11: Alt+Enter both ways, minimise and bring back in full screen and in a race, focus loss in the menu and in a race (silent, paused, next to no processor time, goes on), another window size, closing in the menu and in a race, "Quit game"
  - Under Wayland only start and end. Not checked: more than one screen, focus loss in a network game
- [x] Saves: written, read again after a restart, those of the original are read
  - Checked, 32-bit: a profile with a bought car is there after a restart; the original under Wine continues the career of the port and the port that of the original; the files of both are the same but for the name typed in
  - A damaged, empty or cut file and a folder that cannot be written do not stop the game. When nothing could be saved, it says so

## 64 bits
- [x] Builds and starts with 64 bits
  - Checked: gcc 16 and clang 23. 64 bits are the default now, `BUILD_32` gives the old build
- [x] All recordings are bit-identical with 64 bits, with gcc and clang
  - Checked: 5 of 5 with both compilers, and still 5 of 5 with 32 bits
- [x] Pictures and sound are the same as with 32 bits
  - Checked: 16 pictures and the sound of races on four tracks are equal byte for byte; a save written with 64 bits is equal to the one of the original
- [x] Sanitizers find nothing in menus and races
  - Checked with address and undefined behaviour of clang, 64 bits: races on two tracks with picture, settings dialog, films, profiles, career, race selection, closing. Left out: alignment, shifts and signed overflow, which the original code relies on (`-fwrapv`), and memory that is never freed. Whole races follow below
- [x] The same on real ARM hardware (Raspberry Pi, AArch64): builds, all recordings bit-identical, menus and a race run
  - Checked: Raspberry Pi 4 with Debian 13 and gcc 14. All 15 recordings are bit-identical. A replayed race on its graphics chip (OpenGL 3.1) has about 25 frames per second, the picture is off by 1 of 255 on average.
    Settings dialog, profile, buying a car and the way to the start of a career race by hand, with drawing in software. Not checked: a real display, sound output, a race driven by hand
- [x] Nothing new relies on the byte order: files, packets and pixels are read by functions that a big-endian machine can have its own version of, and what the game itself reads as raw memory is listed in docs/PORTING.md
  - Checked by reading the code only, there is no such machine here

## Solid
- [x] Recordings of a derby and a stunt event of the original, compared with the port
  - Checked: all three derbies, one arena and all six stunts with 2500 steps each, with the driver flying out and up to 55 moving bodies. Equal with gcc and clang, 32 and 64 bits, and on ARM
- [x] Every track and every stunt event loads and runs for a while
  - Checked: all 48 levels of `levels.bed` (there is no 21) with 2000 steps and 16 different cars, with address and undefined behaviour sanitizers and no report. A picture of each was looked at
- [x] A whole race from the start to the results and back, several in a row, memory stays level
  - Checked: `FO_RACES` on races, arena, derby and all stunts, several each, with results, replay and back. 16 races on a track and 24 in an arena stay at the same memory.
    With sanitizers two bugs of the original were found and fixed: bytes behind packed values
- [x] The profile after a finished career race: prize, result and unlocked races are saved and there after a restart
  - Checked with races driven by the autopilot and a new start of the game after each: money for damage, position and car on three tracks; prize and the next race of the course on two, for which a test build slowed the opponents down
- [x] LAN games: they work, or the menu says that they do not
  - Checked in a network of its own: port with port over a whole race with results and back to the lobby, 64 with 32 bits, the host or another player leaves.
    Port with the original, each as the host: search, lobby, choice of the car, race, leaving. No reports from sanitizers
  - Not checked: more than two players, a game between a PC and the Raspberry Pi, internet games (GameSpy is gone)
- [x] The newest state of the decompilation is merged
  - d7bdee9 of 26 December 2026. All recordings equal with gcc and clang, and the states of 3000 steps on all 48 levels are the same as before the merge

## Hidden features
- [x] A list of what the original contains but never finished or never shows (docs/HIDDEN_FEATURES.md): menu entries, scripts, settings, code without a caller
- [x] Splitscreen: an entry in the menu, two players with their own controllers, two views, results. The entry is added when the script is loaded, no changed game file is published. Off or invisible to the simulation of a normal race
  - Checked: from the menu to the race with keyboard and (virtual) gamepad, the other way round, and both on one keyboard, each moves only their own car; pause; two whole races driven by the autopilot with results, replay and back to the menu.
    No reports from sanitizers, all 15 recordings are still equal with gcc and clang
  - Not checked: two real gamepads
- [x] A decision for each of the others: made to work, or why not

## Release
- [x] Finds the game folder, says clearly what is missing, writes to a folder of the user
  - Checked in empty home folders: nothing found, a part of the files, a wrong folder, a second Steam library, choosing the folder and starting again; saved games of the original are copied and the folder of the game stays as it was;
    a folder for saved games that is read-only gives a message. Not checked: the folder dialog of a desktop, only a stand-in for it
- [x] A package that runs on other distributions, with SDL3 inside, built and tested by CI
  - Built by GitHub in Ubuntu 22.04 for x86-64 and ARM, needs only glibc 2.34. Checked with the files that GitHub built: all 15 recordings are equal on a PC and on a Raspberry Pi 4;
    it starts in Debian 12, Fedora, Arch and openSUSE. A package built the same way here shows the menu and plays sound
  - The checks that Ubuntu's compiler adds found a name without enough room (docs/RETAIL_BUGS.md, 11). With them on, 48 levels run for 2000 steps, level 21 does not exist in the game
  - Not checked: playing with a real graphics card and desktop on each of these distributions
- [x] README for players, licences, known problems
  - docs/PLAYERS.md is also in the package, with the licences of SDL3, Lua, zlib and theora
- [x] A strict compiler run at the end: gcc and clang with all useful warnings (`-Wall -Wextra` and more, static analysis), every finding fixed or explained
  - docs/COMPILER_WARNINGS.md: seven findings fixed, the rest explained by kind. The warnings of the game's code were off before, `-DSTRICT=ON` shows them
  - Checked after that: all 15 recordings equal with gcc and clang, menus with sanitizers without reports
- [x] Version 0.1 is tagged and published with the package
  - https://github.com/Torisutan/flatout-pc-sdl/releases/tag/v0.1, commit 45bf23a. The files are those that GitHub built from it, all 15 recordings are equal with them on a PC and on a Raspberry Pi 4
  - Checked with that commit: a race in the network with the original and one between two ports
