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

## Smashy Smash: added, menus not yet tried by hand

- **In the game:** the event `RACE_SMASHYSMASH`: one car, a clock that runs down from five minutes, the count of the destroyed objects and a page that shows them (used by the career). A comment in
  `trackselectionmenu.bed` calls a fourth event of each track "Smashy", another one belongs to a high score for it.
- **Missing were** an entry in a menu, a score during the event, and the numbers for the page. The sorting also read the result of a second driver, number 19 in [RETAIL_BUGS.md](RETAIL_BUGS.md).
- **The port** (`port/game/SmashySmash.cpp`) adds "Smashy Smash" to the menu for one player, shows the money at the top right and the page with the objects at the end.
  Nothing goes into the high scores of the track, and a best score is not kept yet.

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
| Damage on or off in a network game | a comment in `lancreategame.bed` | Both sides would have to agree on it. Left out to stay compatible with the original |
| Key P that throws the car up | `RaceLoop.cpp`, a flag of the settings without a name | Nothing in the game can set the flag. It would change a race, so it stays off |
| Names of a profile that unlock classes, money or a jump | `PlayerProfile.cpp` | Work as in the original |
| F12 for a picture, `-setup` for the settings dialog | `RaceLoop.cpp`, `Startup.cpp` | Work as in the original |
| Double Smash: who fills the tank for the nitro first wins | `RACE_DOUBLESMASH`, `NetworkDoubleSmashScoring` 0x493ea0 to 0x4943e0 | Only in the network, both sides need the port. Has scoring, messages and display, no entry. `CompareDoubleSmashResults` 0x493f30 compares a value with itself |
| Tag | `RACE_TAG`, a comment in `lancreategame.bed` | Only the name and the texts, no rules |
| Crash test dummies as drivers | `ctd_male.dds`, `ctd_female.dds` in `drivers/ragdoll`, `male_ctd.dds`, `female_ctd.dds` in `menu` | Used by the German version. The skins do not fit the models of the versions looked at (1.0 with the patch, GOG, Zoom), the model of the dummy is not in them. With the files of a German copy it should be possible |
| View from the driver's seat | dashboards, steering wheels, `InteriorSpeedMax` and `InteriorRpmMax` | No camera for it, and the models have little detail |
| Car 17, "Skull" | `equipmnt/car17` | All values for driving, but no model and no skins |
| Tracks `town1`, `winter3`, `racing3` | `menu/tracks`, `menu/bg/winter3.tga` | Only the small maps and one picture |
| Sounds: start of an engine, turbo, a big crash of wood, second ones for tyres on snow | `4_3_start_ex.wav`, `turbo_whine_a.wav`, `turbo_pop_high_b.wav`, `super_onlow.wav`, `impact_wood_fall_big.wav`, `tyres_snow_*_2.wav` | Nothing plays them. Could become an option |
