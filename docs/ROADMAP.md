# After 0.1

What comes first is [RELEASE_0.1.md](RELEASE_0.1.md). Nothing here may change the simulation: the recordings stay bit-identical, and each option can be turned off.

- **Windows**, 64 bits, built on Linux with MinGW (`tools/package-windows.sh`)
  - [x] Builds, and all 15 recordings are bit-identical (with Wine). Menus, garage, start of a race and F12 were seen with Wine
  - [ ] Sound, gamepads, network and the choice of the folder tried on a real Windows, then a release with it
- **Hardening**: the address, undefined behaviour, thread, memory and leak sanitizers over races, menus, splitscreen and network, `-fanalyzer` of gcc, `-Weverything` of clang, damaged files and packets.
  Each finding fixed or explained in [COMPILER_WARNINGS.md](COMPILER_WARNINGS.md)
- **Launchers**: a `recomplauncher.json` in the release, an AppImage, and one folder for everything the game writes when a launcher names it (`RECOMPLAUNCHER_DATA`)
- **Widescreen**: more to see at the sides instead of a stretched picture, menus and displays keep their shape
- **Frame rate apart from the simulation**: the simulation keeps its steps of 10 ms, the picture is drawn as often as the screen can show it, with positions between two steps
- **Longer draw distance**: the game files let small things vanish between 50 and 450 m and plants at 150 m, and the far plane follows the option for the visibility. A factor on top,
  for the picture only: what the physics simulates must not depend on it
- **More graphics options**: every size of the desktop, quality of shadows, reflections and textures, vertical sync, limit of the frame rate
- **Vulkan**: a second renderer behind the same interface as the one for OpenGL, probably with the GPU interface of SDL3, which also brings Metal for macOS and Direct3D 12 for Windows
- **Button symbols that follow the input**: Xbox or PlayStation symbols as soon as a button of such a gamepad is pressed, Enter and Esc again with the keyboard.
  SDL knows the kind of gamepad, and the game knows which controller was used last. What is still in the game files and what has to be drawn:
  [HIDDEN_FEATURES.md](HIDDEN_FEATURES.md)
- **Splitscreen for four players**: the original has four views, on the Xbox. The displays have to move out of the way of the map, and the menu needs the entry
- **Other systems**: macOS, more ARM machines, then consoles such as Wii and PSP, which need other renderers and, for the Wii, the other byte order
