# After 0.1

What comes first is [RELEASE_0.1.md](RELEASE_0.1.md). Nothing here may change the simulation: the recordings stay bit-identical, and each option can be turned off.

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
- **Other systems**: Windows, macOS, more ARM machines, then consoles such as Wii and PSP, which need other renderers and, for the Wii, the other byte order
