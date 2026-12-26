# After 0.1

What comes first is [RELEASE_0.1.md](RELEASE_0.1.md). Nothing here may change the simulation: the recordings stay bit-identical, and each option can be turned off.

- **Widescreen**: more to see at the sides instead of a stretched picture, menus and displays keep their shape
- **Frame rate apart from the simulation**: the simulation keeps its steps of 10 ms, the picture is drawn as often as the screen can show it, with positions between two steps
- **More graphics options**: every size of the desktop, quality of shadows, reflections and textures, distance, vertical sync, limit of the frame rate
- **Button symbols that follow the input**: Xbox or PlayStation symbols as soon as a button of such a gamepad is pressed, Enter and Esc again with the keyboard.
  SDL knows the kind of gamepad, and the game knows which controller was used last. What is still in the game files and what has to be drawn:
  [HIDDEN_FEATURES.md](HIDDEN_FEATURES.md)
- **Splitscreen for four players**: the original has four views, on the Xbox. The displays have to move out of the way of the map, and the menu needs the entry
- **Other systems**: Windows, macOS, more ARM machines, then consoles such as Wii and PSP, which need other renderers and, for the Wii, the other byte order
