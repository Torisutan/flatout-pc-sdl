# Hidden features

What the original contains but never finished or never shows, and what the port does with it.
Found by reading the scripts of the menus (entries that are comments or belong to consoles), the table of settings, the keys and command line options the program asks for, and functions that do nothing.

## Splitscreen: works

- **In the game:** the menu with the choice of cars (`splitscreen.bed`), its texts, two or four views, gauges, positions and messages for each view, results, and a camera for a
  divided screen for every car (`splitcamera.ini`). In `multiplayer.bed` the entry of the PC is a comment.
- **Missing were** the entry and the input devices: `SetCarController` is an empty function in the PC version, and all players get the same device. After a key the game also believes that
  a connected gamepad was used, because keys count for gamepads.
- **The port** (`port/game/SplitScreen.cpp`) adds the entry when the script is loaded, no file of the game is changed. Each player drives with the device that confirmed their car:
  keyboard and gamepad, two gamepads, or two players on one keyboard. A gamepad does not listen to the keyboard while somebody else has it.
- **On one keyboard** the first player keeps the keys of the settings, except those the second one needs. The second player has:

  | | Usual | If the first player drives with W, A, S, D |
  |---|---|---|
  | Accelerate, brake, steer | W, S, A, D | arrows |
  | Handbrake | Shift | Delete |
  | Nitro | Q | End |
  | Camera | E | Page up |
  | Look back | X | Page down |
  | Back to the track | T | Home |
  | Gears down, up | 1, 2 | Numpad 1, 2 |

- **Four players** (only on the Xbox in the scripts): the port adds the entry, and reads four gamepads instead of two. At 4:3 the displays of the left views went to the inner edge, see number 18 in
  [RETAIL_BUGS.md](RETAIL_BUGS.md).
- **Three players:** in `splitscreen.bed` the entry is a comment that sets two players, and the program divides the screen only for two and four. The port gives them three quarters and puts the map
  into the last one.
- The menu only offers as many players as there are devices for: two at the keyboard and one for each gamepad.
- **The cross of a gamepad** works as the arrow keys, for the menus. While players share the screen it steers only the car of its own player.

## Double Smash and damage in network games: work

- **In the game:** the event `RACE_DOUBLESMASH` with its own results, messages and display (`NetworkDoubleSmashScoring`), its name in the lobby and in the texts of all languages, a limit of time in the menu
  for everything that is no normal race, and the option "Damage" with its texts, as a comment in `lancreategame.bed`.
- **Missing were** the entries in the menu "Create game", and the event had no end ([RETAIL_BUGS.md](RETAIL_BUGS.md), number 19).
- **The port** (`port/game/NetworkModes.cpp`) puts both into the scripts when they are loaded, no file of the game is changed. The one who fills the bar of the nitro first by smashing things and cars wins. When
  the time is over, the fuller bar does, so using nitro costs points. On all tracks for races.
- **Damage off:** collisions no longer wear the car down. Dents and loose parts are still there. Not in a derby, which would have no loser. The lobby does not show the choice.
- **Tried** with two players on Linux. All players need a port with this event: the original has the mistakes of number 19, and has not been tried. Not tried: more than two players.

## Button symbols of consoles: later

- **In the game:** `data/menu/common.bed` has the places of all symbols of PlayStation 2 and Xbox, the scripts choose them with `getplatform()`, and the menu of the race loads them
  (`IngameMenu.cpp`). The names are Finnish: nelio, risti, ympyra and kolmio are square, cross, circle and triangle.
- **In the texture:** L1, L2, R1, R2, the triggers, both sticks, the cross, start, back, select and the black and white buttons of the first Xbox are still there. On the places of the four
  symbols of the PlayStation and of A, B, X and Y are Enter and Esc.
- **State:** planned for after 0.1 ([ROADMAP.md](ROADMAP.md)). The eight buttons need pictures. The port can read those of the console versions from a file of the player, but not bring them along.

## Not done, and why

| What | Where | Decision |
|---|---|---|
| Xbox Live, system link, voice messages, friends | `xboxlive*.bed`, `systemlink.bed`, only named in the lists of `main.bed` | The scripts are not in the PC version, only the list and the lobby, and the service is gone |
| Games over the internet | GameSpy, `-host`, `-join`, `-password` | The options work as in the original, the service behind the search is gone |
| Editor for tracks and cameras | `editor.bed`, `CameraScript::Save` | Only a frame without modules is left; the camera part of the program has nothing that calls it |
| Older menus: painting, repair, handicap, purchase | `paintmenu.bed`, `repairmenu.bed`, `handicap.bed`, `purchase.bed` | Never loaded, written for an older set of script functions that the program no longer has |
| Smashy Smash, five minutes for one player | `SUBEVENTTYPE_RACE_SMASHYSMASH` in `Scoring.cpp` | The clock and the end are there, but no menu and no results of its own. Not done yet |
| Tag, an event for network games | `RACE_TAG`, texts and a comment in `lancreategame.bed` | Only the name, no rules |
| A 17th car, "Skull" | `data/equipmnt/car17` | Only its values for driving, no model and no textures |
| Pictures for a "mayhem" gauge, a dial in mph and a sign for the wrong way | `data/global/overlay` | Nothing in the program names them |
| Time until a car is put back, as an option of network games | `SessionInfo.ResetTimer` | It is sent to the others, but nothing reads it |
| Key P that throws the car up | `RaceLoop.cpp`, a flag of the settings without a name | Nothing in the game can set the flag. It would change a race, so it stays off |
| Names of a profile that unlock classes, money or a jump | `PlayerProfile.cpp` | Work as in the original |
| F12 for a picture, `-setup` for the settings dialog | `RaceLoop.cpp`, `Startup.cpp` | Work as in the original |
