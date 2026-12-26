# After 0.1

What comes first is [RELEASE_0.1.md](RELEASE_0.1.md). Nothing here may change the simulation: the recordings stay bit-identical, and each option can be turned off.

- **Windows**, 64 bits, built on Linux with MinGW (`tools/package-windows.sh`)
  - [x] Builds, and all 15 recordings are bit-identical (with Wine). Menus, garage, start of a race and F12 were seen with Wine
  - [ ] Sound, gamepads, network and the choice of the folder tried on a real Windows. Released in 0.1.1 without that, at the wish of the owner
- **Hardening**
  - [x] Address and undefined behaviour sanitizers with their strictest settings: no report in the 15 recordings, all 48 levels and network races
  - [x] Damaged packets and a flood of made up ones against a host, in the lobby and in the race: found bugs 12 and 13 of [RETAIL_BUGS.md](RETAIL_BUGS.md), fixed
  - [x] Thread sanitizer from the start to the grid of a race: only reports inside of the software renderer of Mesa
  - [x] `-Weverything` of clang: the kinds that can be bugs are looked through, the rest is style
  - [x] Thread sanitizer in a network race from the lobby to the end, and with splitscreen: found bug 15, two threads that use the same heap and a race that is just being
        deleted. No report after the fix
  - [x] A use of freed memory, seen twice in the client while the host hung because of bug 13: bug 15 fits, it was not seen again since. Not proven, because it could not be repeated
  - [x] Memory leaks at a normal end, after a race: 48 bytes, one object of the menu scripts
  - [x] Damaged saves and settings, cut off, with single wrong bytes and random: found bug 14, `device.cfg` with impossible numbers. Saved games have a check sum
  - [x] `-fanalyzer` for the files of the game, with gcc 14 because gcc 16 ends with an internal error: about 20 of the most suspicious of 138 reports were checked in the code, none is a bug
- **Launchers**
  - [x] `recomplauncher.json` in every package, valid by the schema of RecompLauncher, and everything the game writes goes to `RECOMPLAUNCHER_DATA` when it is set
  - [x] An AppImage for PCs and ARM, which also runs unpacked. Tried the way the launcher does it, from another folder and without `APPIMAGE`, up to the film at the start
  - [ ] Tried with RecompLauncher itself. It comes with the next release, listing the project there needs an account of the owner
- **Widescreen**
  - [x] Sizes such as 1920 x 1080 and 3440 x 1440 in the settings, the first start takes the shape of the desktop. The view gets wider and is not stretched, for one player and with
        splitscreen, in the menus and the garage. Times, position, map and gauges are at the edges. Films, loading pictures and the background of "Select race" stay 4 to 3.
        Pictures of 16 to 9 and 21 to 9 looked at, and the 15 recordings are calculated bit by bit the same with a wide picture
- **Frame rate apart from the simulation**
  - [x] The race is drawn as often as the screen shows a picture, between the steps of 10 ms, and evenly at 60 Hz too. Cars, wheels, drivers, loose parts, objects of the track, shadows and
        cameras are put to a place between the last two steps and back again. All 15 recordings stay the same bit by bit with two more pictures after each step, and in widescreen.
        Measured in a race with 60, 144 and 240 pictures in a second: half of them are less than 0.2 ms beside the right moment. Not seen on a real screen with more than 60 Hz
  - [ ] The menu, which is drawn as in the original
- **Less input lag**
  - [x] Measured in a race with a Radeon RX 9060 XT and a virtual screen of 60 Hz: the picture on the screen shows the race as it was 15 ms ago, before it was 27 ms, and 21 ms with the
        way of drawing of the original. 10 ms with `FLATOUT_SMOOTH=0`. At 144 Hz 15 instead of 17 ms. No picture came late. On a card that is too slow nothing changes
  - [ ] Not measured with a real screen, whose own delay comes on top, nor on Windows
- **More performance**
  - [ ] Measure where the time goes, on a Raspberry Pi 4, as a PC of today is far too fast for a game of 2004: simulation, preparing the picture, OpenGL calls, waiting for the graphics card
  - [ ] Work on the largest parts. Find out with these numbers whether threads are worth it: for the picture beside the simulation, for
        the shadows, or for the calls of OpenGL. The simulation itself stays on one, as its order decides the bits. Known so far: with pictures between the steps the shadows of all cars are calculated again for each picture. The recordings have to stay the same
- **Longer draw distance**: the game files let small things vanish between 50 and 450 m and plants at 150 m, and the far plane follows the option for the visibility. A factor on top,
  for the picture only: what the physics simulates must not depend on it
- **More graphics options**: every size of the desktop, quality of shadows, reflections and textures, vertical sync, limit of the frame rate
- **Vulkan**: a second renderer behind the same interface as the one for OpenGL, probably with the GPU interface of SDL3, which also brings Metal for macOS and Direct3D 12 for Windows
- **Button symbols that follow the input**: Xbox or PlayStation symbols as soon as a button of such a gamepad is pressed, Enter and Esc again with the keyboard.
  SDL knows the kind of gamepad, and the game knows which controller was used last. What is still in the game files and what has to be drawn:
  [HIDDEN_FEATURES.md](HIDDEN_FEATURES.md)
- **Splitscreen for four players**: the original has four views, on the Xbox. The displays have to move out of the way of the map, and the menu needs the entry
- **Other systems**: macOS, more ARM machines, then consoles such as Wii and PSP, which need other renderers and, for the Wii, the other byte order
