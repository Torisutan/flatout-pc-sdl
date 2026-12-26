# The way to 0.1: 64-bit Linux

Every item is ticked with a note on what was checked. For all of them: `tools/trace/test.sh` stays bit-identical, with gcc and clang.

## The game
- [x] Gamepads and wheels, with force feedback, through the game's own controller settings
  - Checked with a virtual gamepad and a virtual wheel (uinput), 32-bit: menus, choice of the controller, saved bindings, races, pause; vibration when hitting a wall; the wheel gets constant force, spring, damper and hits; pulling the gamepad out and in during a race
  - Not checked: real devices, two at once, binding an action to another button
- [ ] Intro videos
- [ ] A choice of resolution, sound and language, as the original has a dialog for them
- [ ] Window: Alt+Enter, minimise, losing the focus, closing it, leaving the game from the menu
- [ ] Saves: written, read again after a restart, those of the original are read

## 64 bits
- [ ] Builds and starts with 64 bits
- [ ] All recordings are bit-identical with 64 bits, with gcc and clang
- [ ] Pictures and sound are the same as with 32 bits
- [ ] Sanitizers find nothing in menus and races

## Solid
- [ ] Recordings of a derby and a stunt event of the original, compared with the port
- [ ] Every track and every stunt event loads and runs for a while
- [ ] A whole race from the start to the results and back, several in a row, memory stays level
- [ ] LAN games: they work, or the menu says that they do not
- [ ] The newest state of the decompilation is merged

## Release
- [ ] Finds the game folder, says clearly what is missing, writes to a folder of the user
- [ ] A package that runs on other distributions, with SDL3 inside, built and tested by CI
- [ ] README for players, licences, known problems
- [ ] Version 0.1 is tagged and published with the package
