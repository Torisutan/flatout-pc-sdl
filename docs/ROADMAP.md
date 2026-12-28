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
  - [x] The settings of the picture, the size, window and antialiasing are on the page of the game in RecompLauncher. A start from there needs no window with settings, takes the full screen in Big Picture mode,
        writes a log for bug reports and says with its exit code when the game is not complete
  - [x] Tried with RecompLauncher 0.95.0-beta.2 on Linux, without its server and on a virtual screen: its developer check has no error, the AppImage is unpacked, a folder of version 1.0 is turned away,
        saved games of the original are taken over, changed settings arrive, Play goes straight into the game and Close Game ends it. Not tried: the launcher on Windows and macOS
  - [ ] Listed there. Needs the account of the owner
- **Widescreen**
  - [x] Sizes such as 1920 x 1080 and 3440 x 1440 in the settings, the first start takes the shape of the desktop. The view gets wider and is not stretched, for one player and with
        splitscreen, in the menus and the garage. Times, position, map and gauges are at the edges. Films, loading pictures and the background of "Select race" stay 4 to 3.
        Pictures of 16 to 9 and 21 to 9 looked at, and the 15 recordings are calculated bit by bit the same with a wide picture
- **Frame rate apart from the simulation**
  - [x] The race is drawn as often as the screen shows a picture, between the steps of 10 ms, and evenly at 60 Hz too. Cars, wheels, drivers, loose parts, objects of the track, shadows and
        cameras are put to a place between the last two steps and back again. All 15 recordings stay the same bit by bit with two more pictures after each step, and in widescreen.
        Measured in a race with 60, 144 and 240 pictures in a second: half of them are less than 0.2 ms beside the right moment. Not seen on a real screen with more than 60 Hz
  - [x] The camera of the menu is drawn where it is at that moment, no longer in steps of 10 ms. Measured with a virtual screen of 60 Hz: its speed from picture to picture is 3 % beside the even one
        on average, before it was 28 %. `FLATOUT_SMOOTH=0` brings the old way back
  - [x] The menu shows as many pictures as a screen with more than 100 Hz: 144 and 240 a second measured with a virtual screen, also without vertical sync, and it keeps to the limit of the options.
        Its camera moves evenly, 0.1 % beside the mean. The pictures in between have no step, so everything else goes as fast as before
- **Less input lag**
  - [x] Measured in a race with a Radeon RX 9060 XT and a virtual screen of 60 Hz: the picture on the screen shows the race as it was 15 ms ago, before it was 27 ms, and 21 ms with the
        way of drawing of the original. 10 ms with `FLATOUT_SMOOTH=0`. At 144 Hz 15 instead of 17 ms. No picture came late. On a card that is too slow nothing changes
  - [ ] Not measured with a real screen, whose own delay comes on top, nor on Windows
- **More performance** (measured on a Raspberry Pi 4, as a PC of today is far too fast for a game of 2004)
  - [x] A race picture is about 1000 to 1400 calls that draw, with 27000 constants. Two thirds of the time of the processor go to the driver of OpenGL, a fifth to the game and the port, the rest to
        the C library. At 640x480 the processor is the limit, at 1280x720 the graphics chip
  - [x] The processor no longer waits for the chip when the game overwrites a buffer: at 1280x720 a picture takes 26 instead of 35 to 39 ms of work, the longest 56 instead of 118 ms, and there are
        27 to 30 instead of 23 to 27 pictures per second. Textures and vertex layouts are only passed on when they change. At 640x480 44 instead of 37 pictures per second.
        The pictures are the same to the last bit
  - [x] Are threads worth it? Not for the simulation, whose order decides the bits, and hardly for a pool of threads: all of the game together is a fifth of the time. Only one thread for the calls of
        OpenGL would help, and only where the processor is the limit: at 640x480 a third less time at best, at 1280x720 nothing. The one of Mesa does not work with the chip of the Pi.
  - [x] Such a thread is not built, as Vulkan brings the third without one (see there)
  - [x] Pixels of materials without an alpha test have shaders without one, so that the chip of the Pi leaves out hidden ones early: about 14 instead of 16 ms for a picture at 640x480 (single runs)
  - [x] Measured on the Pi and not taken over, as nothing was faster (two races each at 640x480, 40 to 42 pictures a second in all of them): the constants in a uniform buffer that stays
        mapped, a vertex array for each layout, constants that did not change not sent again
  - [x] Less work for the graphics chip: with the graphics options, no shadows and half the distance make 34 instead of 25 pictures a second on the Pi at 1280x720 (one race each)
- **Longer draw distance**
  - [x] `FLATOUT_DISTANCE=2` in the environment doubles all distances at which something disappears or loses detail: small things, trees, plants, skid marks and the far plane, from 0.25 to 4.
        Far trees are whole ones then instead of flat pictures. It costs up to more than twice the calls that draw, so 1 stays the default. The simulation is the same with 4, also with pictures
        between the steps, the pictures with 1 are the same as before, and the sanitizers find nothing with 4. Lists of a fixed size that the original does not check grow now
  - [x] A choice in the settings
- **More graphics options**
  - [x] `flatout-sdl -setup` has a page "Picture": draw distance, car shadows (off, as in the original, two and four times as sharp), motion, pictures per second (30 to 240, as the screen, no limit)
        and vertical sync. They are in `Savegame/port.cfg`. Operated in a virtual screen; 30, 60 and 550 pictures per second measured; the recordings are the same.
        All usual sizes and that of the desktop were there already. Reflections are fixed pictures in the original, there is nothing to choose
  - [x] The page in the languages of the game. Only Russian is in English, as the font of the dialog has no Russian letters
  - [x] Textures of the player in place of those of the game, from the folder `Textures` (see PLAYERS.md). With all 404 textures of a race replaced by copies of themselves the pictures are the same to
        the last bit. Larger ones, without compression and with one level only, seen with OpenGL and Vulkan, broken files are left out with a message. The recordings are the same with them.
        Not with them: the loading screens and backgrounds of the menu, which are cut into tiles, the sky as a cube, and formats newer than DXT5
  - [x] The best settings where nothing was chosen yet, at the wish of the owner: size of the desktop, 8 samples, filtering of 16, distance 4x, shadows of 1024. Not on Linux on ARM, and a recording
        keeps those of the original. A race at 2560x1440 with a Radeon RX 9060 XT: 144 pictures a second on a screen of 144 Hz, 3.2 instead of 1.6 ms of work for a picture (one race each)
  - [ ] Larger models. Their shapes are also used for collisions, so only those that are just seen could be replaced. Waits for somebody who has such models
- **Backlog of bugs**
  - [x] Tires went flat for single pictures: the smoothing between two steps drew a wheel that turned by nearly half a turn between them on a straight line, where opposite directions cancel each other out.
        The axis of such a turn now comes from the part of the rotation that does not vanish. Checked with 2 million rotations and against pictures of the original
- **New graphics**, which the original does not have. Each one a choice of its own, none may touch the simulation, first in OpenGL and then in Vulkan
  - [x] Not built: smooth edges of leaves, fences and grass by the samples of the antialiasing. The game draws them twice, the solid part with a hard edge and the soft one over it, so they are smooth
        already. Tried with 8 samples: 0.4 to 1.6 % of the pixels change, and are 2 to 6 % closer to a picture of twice the size (four pictures of two tracks)
  - [x] Drawing with twice the width and height and scaling down ("Supersampling"), in OpenGL and Vulkan. Pictures of both are closer to one of twice the size than without, and without it the same as
        before. Positions stay those of the original. Splitscreen seen, ASan and UBSan clean in both. Off by default: at 2560x1440 it leaves 263 of 493 pictures a second on a Radeon RX 9060 XT
        (one race each), so half the speed. The antialiasing is limited to 512 MB with it
  - [x] Physical particles, at the wish of the owner ("Flying pieces"), in two parts. New pieces: splinters, broken glass and stones from the wheels that lie where they stop and fly up again when a
        car drives over them. And the particles of the game itself: its splinters, sparks, glass, dirt, bits of the ground and water bounce off the track and the cars, smoke slides along them and is
        whirled by other cars, flames lean with the wind. The places of the original stay beside the physical ones, because they decide which cars get new particles, and that takes random numbers
        which the computer drivers use too. Checked: 15 of 15 recordings equal with it on, off, and on with smooth motion; at most 0.28 ms of work in a step of 40 ms on a fast PC (derby and race);
        ASan and UBSan clean; pictures of a derby with OpenGL and Vulkan. On by default except on ARM with Linux. Not looked at closely: flames, smoke against a car. Not measured on the Raspberry Pi
  - [x] Splinters in the colour of the car, pieces that land on objects that can be moved. Two of three splinters have the colour that the paint has where the car was hit, the others are bare metal. All
        pieces and particles bounce off pylons, tyres, barrels and the like, and what comes to rest on one goes with it until it is hit. Checked in a derby: 430 painted splinters, 136 bounces, one that
        lay on something in 16 seconds; the simulation the same with the pieces on and off; 0.07 ms in a step for all of it on a PC, thanks to a grid (0.21 ms without); 15 of 15 recordings equal;
        ASan and UBSan clean in two derbies and a race; Windows build 15 of 15 under Wine. Loose parts of cars, such as a bonnet that fell off, are still flown through
  - [x] Wholly dynamic shadows, at the wish of the owner: one system for everything instead of a picture for each car. A choice of its own beside the shadows of the original, first in OpenGL
    - [x] Where the painted shadows are: `lighting/lightmap1_w2.dds` has the light of the ground in its colours and in the alpha how much of the sun gets there. All 45 light maps have it. So the
          painted shadow can be taken out: light * (shade + sun * new) / (shade + sun * alpha). Ground in the sun is 1.2 to 2 times as bright as in the shade, 2.2 to 4.4 in two of the derbies,
          the stunts and the menu (measured at the edges of the shadows, for each colour), so it has to be measured or read for each track
    - [x] Depth from the light, in OpenGL ("Dynamic shadows", off by default until all of this is done): three maps of the track and two of cars and loose things, each 2048x2048, the first ones
          near the camera. Trees and fences with their holes
    - [x] The ground: takes the painted shadow out and the new one in, also where the sun gets to that was in the shade. How strong the sun is comes from the light map, for 64x64 places of it, because
          one value for a track made the shadows in a derby nearly black. Checked: 15 of 15 recordings equal; the simulation of a race, a derby and a stunt with pictures the same with it on and off;
          OpenGL 3.3 and 4.6 give the same picture. The menu keeps the shadows of the original
    - [x] The floor of the forest got more sun than in the painted shadows: the branches of near trees were missing in the maps, and trees between near and far. Now as dark as painted (seen at two
          places in the forest, new and painted sun beside each other as colours)
    - [x] Buildings and everything with colours in its vertices: these have their shade in them already, without a part of its own for the sun. Only things that move may darken them. Seen on eleven
          tracks of all kinds beside the shadows of the original: as bright as there
    - [x] Blue and green shadows on a racing track (10): where the ground beside a shadow had another colour, the sun got it. Now its colour comes from 10000 places around and only the brightness from
          near ones. In the light maps of 45 tracks the blue of the sun is mostly 0.6 to 0.8 of its red, but in single cells anything from less than 0 to 1.6
    - [x] Cars and loose things: shadows of everything, instead of one value from `shadowmap_w2.dat` for the whole thing. Their shaders have the sun as a constant of its own, so only that gets less,
          with its highlights; a fifth of it stays, as in the original. Checked: 15 of 15 recordings equal; the simulation of a derby with pictures the same with it on and off; OpenGL 3.3 and 4.6
          differ by one pixel of two pictures; no spots on cars seen from near
    - [x] Pylons, tyres, carts, poles and small parts of cars were missing in the maps: the game leaves small things out by their distance from the near plane, which is 400 m behind the camera there.
          Seen in a derby: they throw shadows now, and that of a lamp post lies where the painted one was
    - [x] Shadows of particles, at the wish of the owner: flying pieces, splinters, stones, glass, dirt, water, and smoke and dust as soft ones that let light through (a pattern of points in the map
          that the averaging takes out again). Not of sparks and flames, which are light themselves, nor of the tumbling splinters of the game that are drawn together with those. Checked: pictures
          of a derby and a race with and without them get darker only; OpenGL 3.3 and 4.6 give the same; 15 of 15 recordings equal, the simulation of a derby and a race the same with it on and off
    - [x] Between a sharp and a coarse map there was an edge, seen in the shadow of smoke. Now every pixel changes a little earlier or later. Seen in a race and a derby, OpenGL and Vulkan the same but
          for single pixels; 15 of 15 recordings equal
    - [x] The ground close under cars and loose things gets less light from the sky, also in the shade, where they seemed to float: a sixth map sees them from below. It goes over softly and ends
          1.2 m above the ground. Seen in a race, a derby and on asphalt; OpenGL and Vulkan the same but for single pixels; 15 of 15 recordings equal, ASan and UBSan clean with both. A car right
          under a bridge also darkens the bridge above it
    - [x] The maps of the track are drawn again only when the camera has come a fifth of their size further, and moving things only into maps of their own. Halves the draws in a derby
    - [x] Nets and panes let a part of the light through, like smoke; what the camera cannot see throws shadows too. Shade on the wall of a derby as painted. 15 of 15 recordings equal, the simulation of
          a derby and a race the same with it on and off
    - [x] Splitscreen: maps for each player, with half the width and height. Pictures of a race for two seen, its simulation the same with shadows on and off, one player unchanged to the pixel
    - [x] How fast it is on a fast PC: 1.8 instead of 1.1 ms of work for a picture at 1280x720 (two races each, in turn, which differ much: 452 and 621 instead of 683 and 991 pictures a second)
    - [x] Vulkan: the same shadows, with all maps in one picture. Checked: against OpenGL in a race, a derby and splitscreen there is no more difference than without the shadows; simulation the same;
          all 1191 variants of the shaders pass `spirv-val`; ASan and UBSan clean; 15 of 15 recordings equal
    - [x] Found with it: OpenGL repeated the sides of the cube textures, so at some angles a car got the light of the opposite side at its rear (up to 6500 pixels of a picture). Direct3D 9 stops at
          the edge of a side. Now OpenGL and Vulkan do so too, and their pictures of a derby are equal but for single pixels
    - [x] On by default, at the wish of the owner for the best picture: 431 instead of 969 pictures a second at 1280x720 on a fast PC (one race each). Not on a Raspberry Pi 4, where OpenGL falls from
          42 to 15 at 640x480 and from 35 to 7 at 1280x720. The row in `flatout-sdl -setup` seen and saved
    - [x] Vulkan on the Raspberry Pi 4 could not draw them, as it has pictures of up to 4096x4096 only. The maps are smaller there now: 14.5 instead of 60 pictures a second at 640x480, 8 at 1280x720
  - [x] Darker corners and contacts with the ground (ambient occlusion; "Darker corners", on by default but on small ARM boards). The solid things are drawn a second time, only their depth, because the GPU
        interface of SDL cannot read a depth with antialiasing. From that a picture of half the size with 12 points around each pixel, mixed again along the surfaces. One text for both renderers
        (`port/src/occlusion.glsl`, `tools/shaders.sh`). Checked: the darkening alone looked at in a race, on a race track, in a derby and in splitscreen; OpenGL and Vulkan the same but for single
        pixels, also with supersampling; 15 of 15 recordings equal, the simulation the same with it on and off; ASan and UBSan clean with both; Windows build 15 of 15 under
        Wine. Speed on a PC at 1280x720 with shadows and reflections: 473 pictures a second without, 422 with (one race each)
  - [x] Reflections of the surroundings on the cars, instead of a fixed picture ("Reflections", on by default but on small ARM boards). The original has the same picture of a landscape all over a track, in
        the forest one of a desert. Now a cube of 256x256 is drawn around the car of each player, two of its six sides for a picture, with the other cars, without particles and with the painted shadows.
        The shaders of the original stay, with the highlight of the sun in the alpha of the cube. Checked: cars as pure mirrors show the sky, trees and road where they are; OpenGL and Vulkan the same
        but for single pixels; splitscreen; 15 of 15 recordings equal and the simulation the same with it on and off; ASan and UBSan clean with both,
        also over two whole races in a row; Windows build 15 of 15 under Wine. Speed on a PC at 1280x720 with dynamic shadows: 671 pictures a second without, 300 with (one race each, on a busy PC; later 473 with)
    - [x] Not built: a cube for each of the other cars. They show what is around the car of the player. Tried with that cube 12 meters away from where it belongs: between 0.2 and 0.7 % of the
          pixels change by more than 16 of 255, in five pictures of a forest, a race track and a derby, and side by side nobody could tell. In the menu the cars keep the picture
  - [x] Surfaces with depth ("Rough surfaces", on by default but on small ARM boards), for everything that is lit by a light map or by its colours: ground, walls, buildings, trunks. The game has no normal
        maps, so the brightness of its textures is the height (`GetRelief` in `port/src/GlShader.cpp`). Normals and tangents come from the place of the pixels in the world, which the dynamic shadows
        calculate anyway, so it needs those. The sun lights the bumps, and the texture moves with the direction of the view (parallax, one step). Not on leaves and fences, cars and loose things.
        Checked: forest, racing, winter, derby, stunt and splitscreen; OpenGL and Vulkan the same but for single pixels, with and without antialiasing and supersampling; with it off no pixel
        changes; 15 of 15 recordings equal, the simulation the same with it on and off; all 1913 variants of the shaders with `spirv-val`; ASan and UBSan clean; Windows build 15 of 15 under Wine.
        Speed on a PC that others used too, at 2560x1440 with supersampling: 101 and 100 pictures a second without, 99 and 86 with (one race each, the last one with a stop of 84 ms)
    - [ ] Better maps from a folder of the player. Waits for somebody who paints some
  - [x] Physically based materials ("Materials", on by default but on small ARM boards). The names of the textures tell what a surface is made of (`port/src/Materials.cpp`): tarmac, wet road, ice, snow,
        metal, plastic; everything else stays as it was. The shine of the sun is calculated from roughness and reflectance (GGX), with the bumps of the rough surfaces and in the shadows of the sun.
        Wet road, ice and metal mirror the cube of the reflections, which is right around the car of the player and only roughly further away. In the paint, the alpha of the texture says how polished
        it is: dull paint has a blurred picture and a wide shine. The light in the light maps and vertices stays as it was painted. Windows, leaves and fences are as before.
        Checked: forest, racing, winter, derby, stunt and splitscreen on ice; OpenGL and Vulkan the same but for single pixels, also with antialiasing and supersampling, and without reflections and
        bumps; with it off no pixel changes; 15 of 15 recordings equal, the simulation the same with it on and off; all variants of the shaders with `spirv-val` (18153, 1666 of them different);
        ASan and UBSan clean; Windows build 15 of 15 under Wine
    - [x] Wet road and metal looked at: for a test all tarmac was wet and all signs and cones were metal, on a race track and in a derby. Both look right, the real ones are few and were not seen yet
  - [x] Bright light that glows, with more range than 8 bits a colour ("Bright light", on by default but on small ARM boards). The picture has 16 bits a colour and keeps what is brighter than white;
        before the instruments are drawn that goes through five smaller pictures and back over it, each view of a splitscreen for itself (`port/src/glow.glsl`). How bright something is counts as the eye
        sees it, otherwise a blue sky glows as well. Checked: forest, racing, winter, derby, stunt and splitscreen; OpenGL and Vulkan the same but for single pixels, with and without
        antialiasing and supersampling (which the points above had not been checked with, they are fine too); with it off no pixel changes; 15 of 15 recordings equal, the simulation the same
        with it on and off; all variants of the shaders with `spirv-val`; ASan and UBSan clean; Windows build 15 of 15 under Wine. Speed on a PC at 1280x720 with all effects: 441 pictures a
        second without, 442 with (one race each)
  - [x] Smoke and dust without hard edges where they touch the ground ("Smoke and dust", soft by default but on small ARM boards): over the last half meter to what is behind them they fade, with the
        depth of the darker corners. Checked: the start of a race with the smoke of the wheels, zoomed in; OpenGL 3.3, 4.6 and Vulkan; all 1449 variants of the shaders with `spirv-val`; 15 of 15
        recordings equal, the simulation the same with it on and off, also in splitscreen; ASan and UBSan clean; Windows build 15 of 15 under Wine
- **OpenGL 4.6**
  - [x] Used by itself where it is there, or off with the option "Renderer": the constants of all draws in memory that stays mapped, and draws between which only constants change in one call.
        220 to 670 calls instead of 850 to 2470 in a picture, a tenth fewer instructions of the processor. Checked on a Radeon only: 13 pictures of 6 tracks differ from those of 3.3
        by one level in at most 12 pixels, no errors of OpenGL, nothing from ASan and UBSan. Not checked with the drivers of NVIDIA, Intel and Windows
  - [x] Not built: textures without binding, and the layouts of the vertices read by the shader, though 100 to 400 changes of them in a picture still end a bundle. A picture is about 1 ms of work for the
        processor (race at 1280x720 with a Radeon RX 9060 XT: 1.03 ms with 4.6, 1.08 ms with 3.3, two races each), so nobody would notice
  - [x] Crash when the X server is killed under the running game (`free(): corrupted unsorted chunks`, in 3 of about 20 races). It was not Mesa but our mixer: Xlib ends the program from inside, and the
        thread of the sound card went on mixing into channels that were already freed. Forced with a delayed end and ASan: 4 of 4 races before, none of 10 with the mixer silenced first
  (indirect), textures without binding, shaders compiled to SPIR-V. Chosen by itself where the driver has it. The present one stays for others, such as the Raspberry Pi 4 with OpenGL 3.1
- **Vulkan** with the GPU interface of SDL3, which also brings Metal for macOS and Direct3D 12 for Windows. The Pi has what it needs, but for depth clamping, which can be left out
  - [x] The shaders of the game as SPIR-V, written by the port itself (`SpirvShader`), so that it needs no compiler for shaders. All of five tracks are valid for `spirv-val`, and the 71
        different ones give the same as their GLSL in 40 runs each with random numbers, both calculated by a script. Not run on a graphics card yet
  - [x] The renderer (`GpuRenderer`), as a choice in the settings. Checked on a Radeon: 12 pictures of 4 tracks, 2 to 6 of 100 pixels differ from OpenGL, in the one that was counted nearly all
        by one level and the others at edges, where OpenGL decides ties the other way as it draws upside down. Also antialiasing, clearing a part, a live race, the checks of SDL, ASan and UBSan,
        and OpenGL when there is no Vulkan. Not checked with the validation layers of Vulkan, with other cards and on Windows
  - [x] Faster on the Raspberry Pi 4: 55 instead of 41 pictures a second at 640x480 (three races each, the same 9 seconds, in turn), 33 instead of 31 at 1280x720 (two each), and 15 instead of
        24 ms of work for the processor. Without a screen. Copies are joined, as each is a job of its own for this chip, and stand in the same list as the draws: in one of their own the newest
        vertices came too late there
  - [x] No more hitches of 60 to 140 ms when a race starts on the Pi: SDL takes memory in blocks of 16 or 64 MB, which cost 20 to 90 ms there. Discarded buffers are used again, and textures go to the
        card while the race is loaded. In three races no picture took more than 21 ms of work after the first second, and 60 pictures a second were shown at 640x480. The first picture
        of a race takes 140 ms, 20 to 40 ms more than before. The first race after an installation also compiles the shaders, with pictures of up to 38 ms
- **Button symbols that follow the input**: Xbox or PlayStation symbols as soon as a gamepad is used, Enter and Esc again with the keyboard.
  - [x] In the menus, out of the picture `menucommon`, which every copy of the game has. Y or triangle deletes a profile. The race says START without ENTER
  - [x] The first screen says START instead of PRESS ENTER TO START for a gamepad, and the options name its buttons, triggers and sticks (A or CROSS, RT or R2) instead of BUTTON 1 and RZ-AXIS
  - [ ] Other places in [HIDDEN_FEATURES.md](HIDDEN_FEATURES.md)
- **Splitscreen for four players**
  - [x] Three and four players, in the menu as soon as there are enough devices, with up to four gamepads. With three the map has the last quarter. Checked with four gamepads made by a program: from the
        menu into a race, each gamepad and each cross drives only its own car; three players with a keyboard and one gamepad; pictures at 4:3 and 16:9, with all effects in OpenGL and Vulkan; the simulation
        with four players as before; 15 of 15 recordings equal on Linux and with the Windows build under Wine; ASan and UBSan clean. Not checked: real gamepads, the results after a whole race
- **macOS**
  - [x] Builds on macOS 26 with an Apple chip, starts and says that the game is missing (GitHub's machine)
  - [x] What could make the simulation different: 15 of 15 recordings equal with clang and libc++ on Linux, sorting as in the original instead of that of the system
  - [x] The math functions of macOS give the same results as those of Linux, Wine and the Raspberry Pi: 21 million values, rounded as the game does it (`tools/trace/math.cpp`)
  - [ ] The 15 recordings on a Mac, then a window, sound and a gamepad. Needs a Mac with the files of the game
  - [x] A package (`tools/package-macos.sh`), built by GitHub for every commit: `FlatOut SDL.app` for the chips of Apple and of Intel, from macOS 11 on, with SDL3 inside. Checked on GitHub's Mac: it starts
        on both kinds of chips (Intel through Rosetta), says when the game is missing, looks for it next to itself and needs nothing but the libraries of the system. Without a paid signature of Apple,
        macOS warns when it is opened. Not seen: its window
- **PSP**, 60 pictures a second as the goal. It needs 64 MB so far (PSP-2000 and later), the real one for the tests is a PSP-1000 with 32, of which about 24 are for the game. `port/psp`, on the branch `psp`. All numbers are from the emulator PPSSPP, which does not count what
  waiting for memory costs, so a real PSP is slower
  - [x] The whole game runs there without a picture: 15 of 15 recordings equal to the last step
  - [x] A step of the simulation takes 2 instead of 10 ms. The PSP has no unit for doubles, so sine, cosine, arc tangent, rounding and the product of a double and a float are done with
        integers (`Trigonometry.cpp`). Compared with glibc on a PC for 230 million floats: at most one unit away as a double, no difference as a float
  - [x] A sound mixer with integers (`INTEGER_SOUND`). It also runs on a PC: the difference to the other one in a whole race is 63 dB below the sound
  - [x] A renderer for its graphics chip (`port/psp/Renderer.cpp`): title screen and a race with 8 cars, simulation equal. The chip has no shaders, so each one of the game is reduced to a color per
        vertex or light from above and from the sun, times a texture. Vertices of the track have 16 instead of 24 to 40 bytes, textures at most 64 pixels, sound effects are packed (a quarter of the size, 24 dB
        above the error). 45 of about 48 MB are in use in this race
  - [x] The shape of the picture: the game draws for 480x272 itself, with the wide layout, instead of 640x480 pulled apart
  - [x] Large triangles close to the camera, such as the ground below the car: the chip leaves out a triangle with a corner more than 2048 pixels from the middle, so these are cut before
  - [x] That cutting took 14 ms a picture. It is on the vector unit now, and triangles next to the picture are no longer cut: 60 instead of 400 to 500 in a picture
  - [x] The ground: its map of 2048 pixels with light and color is 512 there, the gravel on top repeats, and the color of the sun's glare no longer tints it
  - [x] `flatout --psp-data psp.bfs` on a PC makes simpler models of all tracks and cars out of the files of the user's own copy, in 10 to 20 seconds, with meshoptimizer. `psp.bfs` belongs next to the other
        archives. 15 of 15 recordings are equal with it. Tracks lose 14 to 49 percent of the vertices that are drawn, cars about a quarter. In the race of track 1 this is only 1.3 MB less and hardly fewer triangles,
        because the cars and what has holes in it are most of the picture there
  - [ ] More of that: simpler trees and fences, small textures already in the order of the chip, packed sounds
  - [x] Simpler models of the cars and wheels from 7.5 and 15 m on. They use the vertices of the full model with fewer triangles, so dents show on them too and they take only about 0.15 MB. A car has about
    12000, 7000 and 5000 triangles, a picture in the first seconds of a race 91000 instead of 111000, of a derby 61000 instead of 78000. A bit of the inside can show through the roof at a distance
  - [x] 5.4 MB less in a race, 38.7 MB instead of 44.2: draw lists, the memory of the scripts and the buffer for changing vertices start small and grow, the pictures for reflections are not kept. The program
    is 0.65 MB smaller without the code that is never called
  - [x] Another 3.7 MB less, 35 MB in a race and 21 in a derby: parts that get dents have their vertices only once, in the order of the chip, and sound effects have half as many samples, which is what the
    mixer has there anyway (duller by 2 dB from 4000 Hz, by 5 from 7000). The program is 1.3 MB smaller without the renderer of SDL. A picture takes 48 instead of 52 ms in this race
  - [x] The shape of the track is in a file (`track.tmp`, written while the track is loaded), only what was drawn last is in memory, at most 1 MB of up to 11. 27 instead of 35 MB in a race, 20 in a derby.
    A picture needs up to 6 small pieces from the file, 5 KB. How long a real memory stick takes for that is not known yet
  - [x] Pictures of the display and menus are packed again after they are made smaller, and the parts of SDL that copy pictures are left out. 1 MB less memory in a race, 1.1 MB less for the program
  - [x] Cars and other models with 20 instead of 36 bytes for a vertex, also with dents. 24 MB in a race, 17.4 in a derby
  - [x] Particles take memory only when there are some, and the scripts have no heap of their own. 22.2 MB in a race, 15.8 in a derby
  - [x] Textures are in the file as well. The derby runs in the emulator with only the memory of a PSP-1000: a heap of 18.6 MB, of which it takes 15.2
  - [x] Sounds and the table of what can be seen from where are in a second file (`data.tmp`), 0.6 MB of sounds stay in memory. 19.9 MB in a race, 13.8 in a derby
  - [x] Equal cars share the points of their dents and their indices, lists get memory when they are used, sounds are packed without copies. 18.8 MB in a race, 12.9 in a derby
  - [x] More of the track is packed, and the recording for the replay is in a file. All 14 recorded tracks run with the memory of a PSP-1000 in the emulator, without a failed allocation (18.2 MB of 18.7 at most)
  - [x] The same for the tracks without a recording: 600 steps on all but track 21, which stops on Linux too, and 1700 on the four that need most. The tree of the visible sectors and the whole recording for the replay are in a file
  - [x] What is drawn from the file has a place of its own, so that the memory does not fall into small pieces in a long race. Pictures that need too much of it get smaller textures. The large triangles are found with the vector unit: 6 to 12 ms less for a picture in the emulator
  - [x] Long races: the list of all pieces of the track that were ever drawn is small, particles and old parts of sounds give their memory back, and the program is 0.7 MB smaller without streams and exceptions. Tracks 12 and 37 are past 10000 steps with 0.7 MB to spare
  - [x] Whole races up to the results, and up to five events in a row, with the memory of a PSP-1000 in the emulator. The second one used to crash: a few MB in many small blocks lay all over the
    memory and left no room in one piece. Blocks of up to 256 bytes now are in a place of their own (`port/psp/SmallBlocks.cpp`), and the menu takes 7.0 instead of 9.5 MB, as `psp.bfs` has its pictures
    with 512 x 384 pixels and the skins of the cars without the level that the PSP cannot draw (295 instead of 191 MB on the memory stick)
  - [x] Pictures that fill the screen, such as the backgrounds of the menu, are no longer slanted: the chip only knows textures with powers of two
  - [x] The replay with the memory of a PSP-1000 in the emulator: a whole race and a minute of its replay, all 29924 steps equal to Linux
  - [x] Leaves and plants get to the chip on a shorter way. With the cutting above, a picture takes 25 to 29 instead of 27 to 33 ms in the emulator, and is the same to the pixel
  - [x] Locks and random numbers no longer look for the running thread by its name: another 1.5 ms less for a picture in the emulator
  - [x] At the edge of the picture, groups of 16 triangles are drawn or left out as a whole: another 1.5 ms less, and the chip gets fewer triangles
  - [x] The game goes on with the next step while the chip draws the rest of a picture. There are three pictures now: before, the chip drew into the one on the screen
  - [ ] The chip is still waited for three times within a picture, when the room for leaves and particles is full
  - [x] `tools/psptest` measures on a real PSP what the emulator does not tell (graphics chip, textures, memory stick, sound hardware). The results decide what comes next. Measured on 2026-12-28 on a PSP-1000 (without the sound hardware and the memory stick): the chip draws 33000 triangles in 24 ms as a list with indices, in 9 as strips with indices and in 3 to 5 without. Far away DXT textures without smaller levels take up to 29 times as long as those with a palette and mipmaps
  - [x] The test whether an object is in the picture is on the vector unit, short lists are sorted in fewer steps, and a matrix is only sent when it changed: 1.2 to 2 ms less
  - [x] The pitch of sounds is calculated without double numbers, which the PSP has to do in software: 0.8 to 1 ms less.
  - [x] The game writes leaves, plants and particles in the order the chip reads, and sorts its lists by merging: 0.9 ms less at 60 and at 30 pictures a second.
  - [x] The matrices and the groups at the edge of the picture are calculated on the vector unit, and the system is only told at every eighth draw that the chip has more to do: another 0.7 ms less.
  - [x] Shaders and textures are no longer looked up by name, the search for what is visible is on the vector unit, and drivers that are not drawn are no longer moved: another 1 ms less. The numbers above also held 0.7 ms a step for writing the test recording, which the game does not do. Without it, everything together takes about 16 of the 16.7 ms at 60 pictures a second on track 1 in the emulator, and about 21 of 33 ms at 30. The time of the graphics chip, the waiting for the memory and the memory stick are still missing, so this has to be measured on a real PSP
  - [x] Cars at the edge of the picture are drawn in groups of triangles as well, and plants next to the picture are left out: 2 ms less on the track where this was the most. Tracks 1, 9 and 12 take 15.6 to 16.3 of the 16.7 ms at 60 pictures a second in the emulator on average, with the same parts missing as above
  - [x] Crashes: the angles between the contact points of two cars are calculated with integers instead of software doubles, with the same result. The slowest picture on track 1 takes 33 instead of 53 ms in the emulator. On four tracks, 20 to 28 of 100 pictures still take longer than the 16.7 ms for 60 pictures a second, none longer than the 33.3 for 30
  - [x] The simpler models of the cars are for 5 and 10 m now, with about 6400 and 2900 triangles instead of 12100. 13 percent fewer triangles in a picture
  - [x] Sounds are unpacked with a table, and what is known about a corner of a triangle is kept for the next ones: a tenth less time for the processor in the emulator
  - [ ] The second processor (Media Engine) for the sound mixer first, then perhaps for the preparation of a picture, with https://github.com/mcidclan/psp-media-engine-custom-core (MIT, its author has to be
        named). It has its own cache and can't call the system. Without it, everything has to go on working on the main one
  - [ ] Fewer triangles: with a quarter of the draw distance (the standard there now) a picture of a race has about 110000 in 520 draws instead of 210000 in 1560, still too many by about five times
  - [ ] What a picture needs of the processor besides the steps: 45 to 56 ms at 25 pictures a second, about 10 are the goal. A step takes 1.6 ms. The emulator does not say how long the chip needs to draw
  - [ ] The sound chip for 32 packed sounds instead of the mixer, and the music, which is off: a song needs 4 MB, it has to be read piece by piece
  - [x] Shadows of the cars and of the flying driver: drawn into the 144 KB that are left of the chip's own memory, the two nearest with 128x128 pixels, ten more with 64x64, up to 80 m away.
        Checked in the emulator: two races against Linux, a derby, a long jump with the memory of a PSP-1000; no measurable time; 15 of 15 recordings equal. How fast the real chip draws them is open
  - [x] The windows of the cars show the sky, as in the original: a mirror of 32x32 pixels, a quarter of it new for each picture, drawn over the glass. 0.1 to 0.3 ms in the emulator. Against Linux
        in two races; 15 of 15 recordings equal; from the menu into a race with the memory of a PSP-1000, also with an older `psp.bfs`
  - [x] Spectators: they are part of the stands and were there already
  - [ ] Reflections in the paint (4 of 100 parts from the front, about 18 from the side, for twice the triangles of a car), how much of the sun is hidden (its glare)
  - [ ] Other tracks, a whole race and going back to the menu within the memory; replays end after two minutes instead of ten
  - [x] Controls (`port/psp/Controls.cpp`), saved games, HOME and `EBOOT.PBP`. In the emulator a quick race can be played from the menu with nothing but the pad, also with the memory of a PSP-1000. Until then only the recordings had run, which hid three things: a buffer that was packed while the loading screen moved (a crash), and the pictures for reflections that nothing draws there (26 seconds before the menu and 17 at the start of a race)
  - [x] Circle closes the pause menu, triangle deletes a profile, and the menus show the signs of the PSP's buttons, which `--psp-data` cuts out of a picture of the user's own copy
  - [x] A second race after the first one with the memory of a PSP-1000: large pictures are read a few rows at a time
  - [x] Sleep mode: open files are opened again, the clock of the game stands still and a race is paused. Tried in the emulator, also in the middle of loading, by making the files unreadable; not on a real PSP yet
  - [x] Drivers, also when they fly through the windscreen: the graphics chip bends them with its own bones, three for each vertex, and `--psp-data` makes simpler ones for a distance. About 0.2 ms of the processor for a picture in the emulator
  - [x] `--psp-data` of the Windows version writes the same file, byte for byte, as the one of Linux (tried in Wine)
  - [x] Music: `--psp-data` packs the songs like the other sounds, with 22050 Hz, and they are read piece by piece while they play, a second and a half ahead, with 37 KB of memory. The file grows from 562 to 709 MB
  - [ ] Network play
  - [x] Loading takes 8 instead of 21 seconds to the menu and 4 instead of 14 to a race in the emulator, which does not count the memory stick: `--psp-data` stores the pictures with the size and the
    format that the chip gets, the sounds packed, and what else a race reads without compression. `psp.bfs` has 562 instead of 295 MB for that. The light of the tracks is as fine as in the recordings
    now, the game's default quality had made it coarse
  - [x] The picture of the loading screen is no longer slanted
  - [x] Several minutes of driving by pad and a derby up to its replay with the memory of a PSP-1000. A game that was not a recording had all extras of the PC, crashed after a minute and a half and showed
    the clock with a coarse picture. The PSP has the options of the original now, also without smooth motion (`smooth = 1` in `port.cfg` brings it back for 1.4 MB)
  - [x] A race on a real PSP-1000 (2026-12-28, over USB with PSPLink): 600 steps of track 1 with 8 cars, equal to the original to the bit. The first try ended with an exception, as a real PSP traps when a number gets too large
  - [x] Textures with palettes and mipmaps, the 4 MB of extra memory for what is drawn, and vertices without indices: a picture at the start of track 1 took 84 ms on the PSP-1000, then about 53, plus 3.3 ms for each step
  - [x] Pictures with 16 bits and dithering, and 816 KB of vertices in the memory of the graphics chip instead: 47 ms. While the chip reads from the main memory, the processor has to wait for it
  - [x] Shadows of cars only where the camera looks: 45 ms
  - [x] When many bodies hit each other, a step takes up to 15 ms on the PSP: the race gets slower for that moment instead of standing still
  - [x] Sounds that nobody can hear are not mixed on the PSP: 5 ms less for a picture
  - [x] Parts of the cars that nobody can see are not drawn on the PSP, and what runs in each step lies together in memory
  - [x] The sound hardware of the PSP plays the sounds: a picture takes 75 ms instead of 91 at the start of a race
  - [x] Sine, cosine and arc tangent with 32 bits where that is enough for the same result, and a smaller drawing function: 73 ms
  - [x] Fewer triangles are cut, and a draw does not look for the texture that the one before had: 71 ms
  - [x] The functions lie in the memory so that they push each other out of the 16 KB cache of the processor less often (`port/psp/order.txt`, found with a model of the cache): 63.5 ms
  - [x] The camera calculated the same three powers in every step, now it remembers them: 62 ms
  - [x] The view ends at 400 instead of 1000 m, as long as no longer draw distance is chosen: 58 ms. The hills of the sky fill the gap. On the winter track 14 they are brown, with a thin dark strip below
  - [ ] The rest of the way to 33 and then 16.7 ms on a real PSP. With a chip that draws nothing the processor alone took 38 ms (13 in the emulator): most of it is waiting for the memory
  - [ ] On a real PSP: the menu and the pad by hand, sound, sleep mode, HOME, the memory stick instead of USB
- **Other systems**: more ARM machines, then consoles such as the Wii, which needs another renderer and the other byte order
