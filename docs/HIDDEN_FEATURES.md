# Hidden features

What the original contains but never finished or never shows. Work in progress.

## Splitscreen

- **In the game:** the menu with the choice of cars (`data/scripts/splitscreen.bed`), its texts, two to four views, gauges, positions and messages for each view, and a
  camera for a divided screen, but only for the first car (`splitcamera.ini`). In `multiplayer.bed` the entry of the PC is a comment, consoles have it.
- **State:** a race of two players started by a script runs, with both views and displays.
- **Missing:** the entry in the menu, and controllers: `Game::LoadLevel` gives all players the same one, `SetSplitScreenPlayerController` stores a choice that nobody reads.

## Button symbols of consoles

- **In the game:** `data/menu/common.bed` has the places of all symbols of PlayStation 2 and Xbox, the scripts choose them with `getplatform()`, and the menu of the race loads them
  (`IngameMenu.cpp`). The names are Finnish: nelio, risti, ympyra and kolmio are square, cross, circle and triangle.
- **In the texture:** L1, L2, R1, R2, the triggers, both sticks, the cross, start, back, select and the black and white buttons of the first Xbox are still there. On the places of the four
  symbols of the PlayStation and of A, B, X and Y are Enter and Esc.
- **State:** planned for after 0.1 ([ROADMAP.md](ROADMAP.md)). The eight buttons need pictures. The port can read those of the console versions from a file of the player, but not bring them along.
