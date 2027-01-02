# FlatOut SDL

*FlatOut* from 2004 as a native program for Linux, Windows and macOS, all with 64 bits. The races are calculated bit by bit as in version 1.1 of the original.
Source, news and bug reports: https://github.com/Torisutan/flatout-pc-sdl

**You need your own copy of the game.** Nothing of it is in this package.

## What you need

- Linux with 64 bits (x86-64 or ARM), glibc 2.34 or newer: Ubuntu 22.04, Debian 12, Fedora 36, SteamOS 3 and everything after them. Or Windows 10 or 11 with 64 bits. Or macOS 11 or newer, where no race was tried yet
- Graphics with OpenGL 3.3, or 3.1 with `GL_ARB_sampler_objects`, like the Raspberry Pi 4
- The files of the game with the patch 1.1, which those of GOG and Steam already have

## Starting

1. Install the game. The ones on GOG and Steam work. Steam on Linux only downloads it when Proton is turned on for it (Properties, Compatibility).
2. The game from GOG needs nothing more: its files are not in archives (`.bfs`), but in the folder `data`, and its exe may be packed with UPX. The game from Steam needs nothing either, as long as no beta is chosen for it there: since 2024 it is a version by ZOOM Platform with the patch, more languages and repaired cars, sounds and menus, which all come along, music included. Its achievements and its pictures of gamepad buttons belong to its own program and are not here. Only copies from a disc and the old version 1.0 among the betas of Steam need the patch 1.1: put its `patch1.bfs`, `patch.ini` and `flatout.exe` into the folder.
3. Start it: the `.AppImage` after making it executable, `./flatout-sdl` of the archive, `flatout-sdl.exe` on Windows after unpacking everything, or `FlatOut SDL.app` on macOS. That has no signature of Apple: when macOS refuses to open it, allow it once in the system settings under Privacy & Security. It looks for the game in the current folder, next to itself and in the folders of Steam and GOG. If it finds nothing, it asks for the folder. `--data FOLDER` names it directly.
4. The first start asks for language, resolution and sound. `./flatout-sdl -setup` shows this window again.

On Arch Linux, `makepkg -si` in a folder with one of these files installs the program: [`flatout-sdl`](https://github.com/Torisutan/flatout-pc-sdl/blob/main/port/linux/arch/flatout-sdl/PKGBUILD) is the newest release,
[`flatout-sdl-git`](https://github.com/Torisutan/flatout-pc-sdl/blob/main/port/linux/arch/flatout-sdl-git/PKGBUILD) the newest state of the development, which may have faults.

Saved games, options and pictures are in `~/.local/share/flatout-sdl`, on Windows in `%APPDATA%\flatout-sdl`, on macOS in `~/Library/Application Support/flatout-sdl`. Saved games that are in the folder of the game are copied there at the first start, the
folder of the game itself is never changed. Both programs read each other's saved games.

With [RecompLauncher](https://recomplauncher.com) choose the folder of the game in its setup. The first start needs no choices then: the size is that of the desktop, the language that of the system, and
the settings of the picture are on the page of the game in the launcher. "Settings Window" there shows the window with language and sound. Saved games, options, pictures, your own textures (`Textures`) and
the messages of the last two starts (`logs`) are in the folder `recompdata` that it makes.

## Keys

| | |
|---|---|
| Alt+Enter | full screen or window. `--window` and `--fullscreen` choose it for one start |
| F12 | saves a picture, in a race |
| Arrows, space, Ctrl | drive, handbrake, nitro. The rest and gamepads can be set in the options |

## Gamepad

The same for every gamepad and for all players in splitscreen, by the names on an Xbox gamepad. On others it is the button in the same place. The options can change it.

| | |
|---|---|
| Right and left trigger | accelerate, brake |
| Left stick | steer |
| A, B | handbrake, nitro |
| X, Y | look back, camera |
| Right and left shoulder | gear up, gear down |
| Back, Start | back to the track, pause |
| Cross | menus, steers as well |

## Picture

The first start chooses by the graphics of the computer:

- **A graphics card, or a Mac:** the best but for the drawn size of 2x2: the size of the desktop, all antialiasing and filtering, the longest draw distance and shadows of everything.
- **Graphics that are built into the processor**, as in most laptops, or a computer without Vulkan: at most about 1920 x 1200 (on a larger screen of an unusual shape up to 1440 lines), antialiasing 2x, one and a half times the draw distance, dynamic shadows, rough surfaces, realistic materials, dirt and snow, but not what costs most: realistic and glowing light, sunbeams, darker corners, reflections and smoothing over time. A fast one can take more of them.
- **A Raspberry Pi and other small ARM boards**, or when the processor has to draw: the picture of the original.

What was chosen once stays. If it is too slow, start with `-setup`: a smaller size and less antialiasing help first, then the choices under "Picture" (down to "Drawn size" in the table) and "Effects" (from "Flying pieces"). The value of the original is always among them.

| | |
| --- | --- |
| Draw distance | from how far away trees, plants and small things are drawn. More needs more computing power |
| Car shadows | off helps slow machines, the sharp ones have two or four times as many pixels |
| Motion | Smooth: a race is drawn as often as the screen can show it, also with more than 100 Hz. Original: only after a step of the game, with the shortest delay |
| Pictures per second | a limit saves power |
| Vertical sync | off: the picture may tear |
| Renderer | OpenGL 3.3: for a graphics driver that shows wrong pictures with OpenGL 4.6, which is used where it is there. Vulkan: new, and little tested yet, but faster on a Raspberry Pi 4. Path tracing: **still very noisy, the picture grains and flickers while driving**, so it is for trying out. All light is followed through the scene, with real shadows, bounced light and reflections, also shadows of smoke, dust and spray. Fine things such as wire fences are a little blurred while driving. It needs a fast card: a Radeon RX 9060 XT draws 60 pictures a second at 1920x1080 in whole races with "Drawn size" Automatic, and about 40 at the full size in a forest. Most choices on the page "Effects" mean nothing to it. It is only in the list with a graphics card that can follow rays (such as GeForce RTX, Radeon RX 6000, Intel Arc and newer) |
| Drawn size | Automatic: the race is drawn as large as the graphics card manages 60 times a second (or as often as "Pictures per second" lets it, when that is less), and gauges and texts stay sharp. Path tracing goes down to 0.4 times the width and height, and FSR 3.1 by AMD makes it sharp again, on graphics cards of all makers. All other renderers go down to half and make it larger from several pictures, when "Flicker" is "Smoothed over time"; else they draw as large as the screen. 2x2: drawn with twice the width and height and scaled down. The finest picture, for fast graphics cards only. 2/3 and 1/2: the race is drawn smaller and made larger from several pictures, for large screens such as 4K when the other options are too slow; it is softer while driving, gauges and texts stay sharp. Not for a Raspberry Pi, where the plain picture is faster. Changes with the next start |
| Upscaling | Only on Windows, and only for path tracing. FSR 3.1 runs on every graphics card that can do path tracing. FSR 4 uses a trained network: calmer, and without single bright dots in leaves, but it takes a little longer. It needs a Radeon RX 7000 or newer and the two files `amd_fidelityfx_...dll` beside the program; where it does not run, FSR 3.1 takes its place. Changes with the next start |
| Flying pieces | splinters in the colour of the car, sparks, glass, dirt, water and smoke hit the track, the cars and what stands around, and more pieces stay on the track for a while. Off: as in the original |
| Dynamic shadows | everything throws a shadow on everything: cars, trees, buildings, loose things, pieces and smoke. Costs about as much as the whole rest of the picture. Off: the painted shadows of the track and one for each car, as in the original |
| Reflections | Surroundings: paint and windows of the cars show what is really around them. Also on the ground: ice, wet road and metal floors mirror the cars, signs and trees that are on the screen as well, and so do lakes and brooks, which get clear edges and glitter in the sun. That needs "Dynamic shadows", "Flicker: Smoothed over time" and, but for the water, "Materials". Original: a picture of a landscape, the same all over a track |
| Darker corners | On: corners, wheel arches and places where things stand on the ground get less light |
| Smoke and dust | Soft edges: they get thinner where they touch the ground or a car. Original: they are cut off there |
| Bright light | Glowing: the sun, sparks and light on chrome shine beyond their edges. Changes with the next start |
| Rough surfaces | With depth: gravel, asphalt, ice and walls have bumps that the sun lights from its side, and the ground near the camera has finer grain than its texture. Deep: everything near the camera whose texture shows depth has it (with "Materials", and also with path tracing): gravel, mud, sand and snow, grass and forest ground, joints between bricks and stones, roof tiles, gaps between boards, bark, hay, and the tread and rims of the tyres. What is higher hides what is behind it and throws small shadows (those not with path tracing). Flat on purpose: signs, leaves, water, ice, pipes, tents, and the bodies of the cars. Deep, with ruts: the wheels also press ruts into gravel, mud, sand and snow that stay until the end of the race, and water gathers in the deepest ones of the mud (with "Reflections"). Only seen: the cars drive as before. Needs the dynamic shadows, changes with the next start |
| Materials | Realistic: ice, wet road and metal mirror the surroundings, one sees into the ice of frozen lakes, with its cracks and bubbles, the low sun shines on tarmac and snow, whole paint has a clear coat, dull paint blurred reflections, and scratches show bare metal. Needs the dynamic shadows, changes with the next start |
| Light | Realistic: the sun is stronger against the shade, cars take on the colours of sky and ground (with "Reflections: Surroundings"), bright places such as clouds, snow and chrome keep their shape instead of ending in white, and contrast is that of film. "Realistic, by place": cars and loose things also get less light from the sky in buildings and under trees, and a little of the colour of the ground around them. This is calculated each time a track is loaded, about a second on a fast computer, and needs the dynamic shadows. Shows most with them, changes with the next start |
| Brake lights and fire | Light the surroundings: brake lamps, burning engines and sparks shine on the ground and the cars near them, and glow themselves with "Bright light" or "Light". Needs the dynamic shadows or path tracing. With path tracing their light throws shadows |
| Flicker | Smoothed over time: each picture is mixed with those before it, so edges, leaves, fences and gravel flicker less. While driving the picture is a little softer. Changes with the next start |
| Air | Sunbeams: a little haze where the sun gets through between trees and houses. Seen towards the sun. "Sunbeams, clouds": the clouds also have a body, with light from the sun and a shaded side. Needs the dynamic shadows or path tracing, which has the sunbeams but not the clouds |
| Weather | Snow in winter: light snow falls on the winter tracks. Flakes close to the ground have soft shadows (with the dynamic shadows). "Snow and rain": it also rains on all other tracks, under a grey sky, with wet ground, puddles, and drops on the windows and (with "Materials") the paint of the cars. The puddles start small and fill for two to five minutes, lie elsewhere in each race, and the wheels throw water out of them. That needs the dynamic shadows or path tracing, looks best with "Reflections: Also on the ground" and "Air: Sunbeams, clouds", and changes with the next start. Only seen: the cars drive as before |
| Dirty cars | On: mud, sand and snow stick to all cars, a few spots at first and more over a long race, most at the bottom and the back. The wheels get dirty sooner, but only thinly. It wears off slowly where the ground gives no more, rain washes it off faster, and puddles and other water fastest. Each race starts with clean cars. Only seen: the cars drive as before. Needs the dynamic shadows or path tracing, changes with the next start |
| Time of day | Another: the race takes place under another sun and sky, mostly dusk or sunrise. Other clouds: a third one, mostly with the same sun as "Another". Changes each race: the next of them for each race, the original one too. At dusk and dawn the lamps of the stadiums and streets shine (with "Brake lights and fire"), until somebody knocks them over. They are in the files of the game, but it never shows them. The light and shadows on the track are calculated anew while it loads, which takes up to about a second longer on a fast computer. Some tracks have no other sky and stay as they are, and on some the change is small. Needs "Dynamic shadows" or path tracing. Only seen: the cars drive as before |

On a slow machine, half the distance and no shadows help most: a Raspberry Pi 4 shows about 34 instead of 25 pictures per second at 1280 x 720.

None of this changes the driving, which is calculated in the same steps as in the original. The choices are in `Savegame/port.cfg`. For one start they can also be given in the environment, such as
`FLATOUT_DISTANCE=2`, `FLATOUT_SHADOWS=512`, `FLATOUT_SMOOTH=0`, `FLATOUT_LIMIT=60`, `FLATOUT_VSYNC=0`, `FLATOUT_SCALE=2`, `FLATOUT_UPSCALER=4`, `FLATOUT_PIECES=600`, `FLATOUT_DYNAMIC=1`, `FLATOUT_REFLECTIONS=2`, `FLATOUT_OCCLUSION=1`, `FLATOUT_EDGES=1`, `FLATOUT_GLOW=1`, `FLATOUT_RELIEF=1`, `FLATOUT_MATERIALS=1`, `FLATOUT_LIGHT=1`, `FLATOUT_LAMPS=1`, `FLATOUT_CALM=1`, `FLATOUT_AIR=1` and `FLATOUT_RENDERER=3.3` (1 is Vulkan).
`--size 1920x1080` (or `--size desktop`) and `--antialiasing 4` do the same for the size and the edges, `--settings` shows the window with the settings before the game.

## Widescreen

The settings (`-setup`) have wide sizes such as 1920 x 1080. The view gets wider and nothing is stretched. The films and a few pictures are 4:3 and keep their shape.
Choose 1440 x 1080 or another size of 4:3 for the picture of the original.

## Splitscreen

The original has it in its files, but not in the menu of the PC. Here it is under Multiplayer, for two to four players: two can share the keyboard, and each
gamepad is for one more. It has to be connected when the game starts. Each player drives with the device that chooses their car. When two use the keyboard, the first one keeps the keys of the options and the second one has:

| | Usual | If the first player drives with W, A, S, D |
|---|---|---|
| Accelerate, brake, steer | W, S, A, D | arrows |
| Handbrake | Shift | Delete |
| Nitro | Q | End |
| Camera | E | Page up |
| Look back | X | Page down |
| Back to the track | T | Home |
| Gears down, up | 1, 2 | Numpad 1, 2 |

## Your own textures

Textures from the folder `Textures`, next to the saved games, take the place of those of the game. A file there has the same path and name as in the game, for example
`Textures/data/cars/car_1/skin1.dds`. The folders of the game are not changed, and the driving stays the same.

- With `FLATOUT_LIST_TEXTURES=1` in the environment the program writes the names and sizes of all textures it loads to the terminal.
- The files are DDS files with DXT1, DXT3, DXT5 or 32 bits without compression, with a width and height of 4, 8, 16 and so on up to 4096. Smaller levels are made when the file has only one.
- Many textures of the tracks use the transparency for something else, and have a colour where they are transparent. A program that drops this colour when it scales leaves black spots on the road.
- With "Materials" on, a texture can also have maps for its surface, for example `skin1_normal.dds` and `skin1_roughness.dds` beside `skin1.dds`. Each works alone, also with the texture of the game, and may have
  another size. The normal map is as in OpenGL and Blender: red to the right, green up (turn green around for one made for DirectX). In the roughness map black is polished and white matt. They work on ground,
  walls, cars and loose things, not on leaves, fences and glass. Dented paint shows the damage of the game instead.
- Loading screens, backgrounds of the menu and the sky cannot be replaced yet.

## Network games

Games in the local network work, also together with the original version 1.1 (tested with Wine). The original never had a list of games on the internet on the PC. This version can have one, but there is no public server for it.

**Bots**: in the lobby the host has "Add bot" and "Remove bot". Up to seven computer drivers take part in races, derbies and Double Smash, each with a random car that the game allows. When a player wants to join a
full game, a bot makes room. The computer of the host drives them, so only the host needs this version. Every bot costs the host some upload, about as much as another player.

**A list of games** needs somebody who runs `flatout-server`, which is in the packages for Linux and Windows. It also works for a few computers at home, and that is how it is set up: until you change it, it only answers
computers in the same network. The list has changed after version 0.4.3: server and players need the same one.

- **The server**: `flatout-server flatout-server.ini`. The file beside it has every setting with an explanation: port (UDP 23760), whether the whole internet may ask (`internet = no`), limits, and how much it may pass on. At the
  start the server writes the line for the players, such as `server = ADDRESS:23760#K7QM-2XPA-9RTD-4HWE`. The code belongs to its key, which it makes at the first start (`flatout-server.key`, keep it to yourself).
  On Linux, `flatout-server.service` starts it with systemd. It needs no rights and hardly any power or memory, a Raspberry Pi is enough.
- **The players** write this line with the address of the server into `Savegame/port.cfg` while the game is closed, or start it with `--server ADDRESS:23760#CODE`. Names and IPv6 (`[fd00::5]:23760#CODE`) work too. Then "Multiplayer"
  has the entry "Internet games", and "Create game" the line "Internet". It is off, so a game is only listed when the host wants it. Without a server the game sends nothing to the internet.
- **Everything is encrypted**: what the game and the server say to each other, and the race itself from player to player. Without the code in the line it is too, but then the game cannot tell whether the right server answers.
- Nobody has to change their router: the server tells both sides the address of the other, both send at once, and the routers let the answers in. Where that fails (many mobile networks, some CGNAT), the server passes the
  packets on. It cannot read them. As soon as the direct way works, the game goes over to it.
- Everybody who may ask the server gets the addresses of the hosts and the names of their games. The server writes nothing down but its key.
- Only games with the same car files are listed, because the new version on Steam has changed two cars. When the server does not answer, or has another code, the game says that it does not answer.

**"Join by address"** in the menu "Multiplayer" finds a game outside of the local network. Type the address of the host, such as `203.0.113.5`, `name.example.net` or `2001:db8::5` (IPv6), with the keyboard, Ctrl+V or a gamepad. A
`:PORT` behind it is only needed when the host has changed `Network.Port` in `Savegame/options.cfg`, with IPv6 as `[2001:db8::5]:PORT`. The game then appears in the list as usual. The last address is remembered.

- **The code**: the lobby of the host shows one, such as `K7QM-2XPA-9RTD-4HWE`. Send it to the others together with the address, and they type both: `203.0.113.5#K7QM-2XPA-9RTD-4HWE`. With it nobody else can pretend to be the
  host. It stays the same, because it belongs to the file `Savegame/network.key`. Do not give that file away; without it the next start makes a new one with another code.
- **Encryption**: what goes through an address that was typed is always encrypted, and the lobby then says "Encrypted". Without the code it is encrypted too, but the game cannot tell whether it really is the host who answers.
  Players who came in this way do not learn the addresses of each other, the computer of the host passes everything on. The local network is not encrypted.

- **The host** needs this version of the port too, and has to let UDP on the ports 23756 and 23757 through: in the firewall, and in the router as a forwarding to this PC. With IPv6 the router needs no forwarding, but nearly always a
  permission for these ports. Players who only join need nothing.
- **Without access to the router**, a virtual network such as Tailscale or ZeroTier works as well: everybody joins it, and the players type the address that the host has there.
- Many internet connections share one IPv4 address with other customers (CGNAT, DS-Lite). Nobody can reach a host there with IPv4. Often IPv6 works, when the other players have it too. Else another player has to be the host, or use a virtual network.
- Give your address only to people you trust, and close the ports when you are done: the code for network games is from 2004. It has been checked and tried with forged and damaged packets, and what was found is fixed, but that is no proof that nothing is left. The code only protects the players who join: the host lets in everybody who knows the address.
- Your own car never waits for the others: it is driven on your PC, and the line only decides how soon you see what the others do. The host of a race with eight players sends about 300 KB in a second, with two players 7.
- Tried with simulated lines on one PC, with up to eight players, not over the real internet yet. With 300 ms there and back and 5 % lost packets, cars were nearly always less than half a metre from their
  true place. In a gap of the line the cars of the others go on as they were and then jump to their place. After about 10 seconds without an answer a player is out of the game.

"Create game" has two choices that the original hides: the game type "Double Smash", where the one who fills the bar of the nitro first by smashing things wins, or has the fuller one when the time is over, and
"Damage". For Double Smash all players need a version of this port that has it.

Up to version 0.4.1 the player who joined last never finished a race or derby in a network game. All players should use a newer version.

## Known problems

- Path tracing is very noisy: the picture grains and flickers while driving. For playing choose "Automatic" as the renderer. A larger "Drawn size" may help a little if the graphics card has time left.
- The effects since version 0.2.2, and path tracing, were made and measured with one AMD card on Linux. If something looks wrong, choose OpenGL 3.3 as the renderer or the original value of the effect, and please report it.
- The version for Windows is new. All recorded races are the same there, but sound, gamepads and network games were only tried with Wine or not at all.
- Not tested yet: several real gamepads in splitscreen, more than two computers in a network game, more than one screen, a real steering wheel.
- On a Raspberry Pi 4 a race has about 30 pictures per second at 1280 x 720. At 640 x 480 it is about 40, and 55 with Vulkan.

If something goes wrong, start the program in a terminal and add what it writes to the bug report.

FlatOut is a trademark of its respective holder. This project isn't affiliated with or endorsed by Bugbear Entertainment or the game's publishers.
