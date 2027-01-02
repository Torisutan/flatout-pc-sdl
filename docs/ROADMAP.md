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
  - [x] Listed there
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
  - [x] `flatout-sdl -setup` has a page "Picture" (and since 2026-12-28 a page "Effects" for the other options below): draw distance, car shadows (off, as in the original, two and four times as sharp), motion, pictures per second (30 to 240, as the screen, no limit)
        and vertical sync. They are in `Savegame/port.cfg`. Operated in a virtual screen; 30, 60 and 550 pictures per second measured; the recordings are the same.
        All usual sizes and that of the desktop were there already. Reflections are fixed pictures in the original, there is nothing to choose
  - [x] The page in the languages of the game. Only Russian is in English, as the font of the dialog has no Russian letters
  - [x] Maps of the player for normals and roughness beside them (`NAME_normal.dds`, `NAME_roughness.dds`), read by the shaders of "Materials". Without such files every picture is as before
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
    - [x] Better maps from a folder of the player (above)
    - [x] Finer grain on the ground where its texture is stretched, near the camera: the shader reads the fine parts of the same texture once more, 6 times smaller, as colour and as bumps that are never steep (`GetGrain` in
          `port/src/surfaces.glsl`). Instead of larger textures made on the computer of the player, which would need up to 2 GB of memory and time to load. Not on walls: their patterns would come back in small
  - [x] Physically based materials ("Materials", on by default but on small ARM boards). The names of the textures tell what a surface is made of (`port/src/Materials.cpp`): tarmac, wet road, ice, snow,
        metal, plastic; everything else stays as it was. The shine of the sun is calculated from roughness and reflectance (GGX), with the bumps of the rough surfaces and in the shadows of the sun.
        Wet road, ice and metal mirror the cube of the reflections, which is right around the car of the player and only roughly further away. In the paint, the alpha of the texture says how polished
        it is: dull paint has a blurred picture and a wide shine. The light in the light maps and vertices stays as it was painted. Windows, leaves and fences are as before.
        Checked: forest, racing, winter, derby, stunt and splitscreen on ice; OpenGL and Vulkan the same but for single pixels, also with antialiasing and supersampling, and without reflections and
        bumps; with it off no pixel changes; 15 of 15 recordings equal, the simulation the same with it on and off; all variants of the shaders with `spirv-val` (18153, 1666 of them different);
        ASan and UBSan clean; Windows build 15 of 15 under Wine
    - [x] Wet road and metal looked at: for a test all tarmac was wet and all signs and cones were metal, on a race track and in a derby. Both look right, the real ones are few and were not seen yet
  - [x] Light that is added up as light ("Light", on by default but on small ARM boards). The numbers of a picture are not amounts of light: to multiply them comes to the same but for a constant, to add
        them does not. So sun and sky, shine, reflections and glow are added as light (`LINEAR` in `port/src/surfaces.glsl`), may be brighter than white, and come into the picture with a curve like that of
        film (`port/src/glow.glsl`). The picture itself keeps the numbers of the game while it is drawn, so smoke, glass and leaves mix as before. The curve is the same for every track; it does not adapt to the brightness
  - [x] Smooth normals for the track, part of "Materials" and "Rough surfaces" (`port/game/Normals.cpp`). The files have none, so the shine showed every triangle. They are calculated when a track is loaded (20 to 50 ms):
        triangles that differ by less than 45 degrees are one round surface. Trunks of trees and other objects with a matrix of their own stay flat
  - [x] Light of the sky by direction on cars and loose things, part of "Light", with "Reflections: Surroundings". In the game it is the same from all sides. The smallest level of the cube of reflections has one colour
        for each side, and what a surface gets depends on where it faces (`GetSkyColor` in `port/src/surfaces.glsl`). On average it stays as bright as in the game. At most 0.05 ms on an RX 9060 XT at 1920x1080
  - [x] Paint of the cars, part of "Materials": a clear coat that mirrors sharply where the paint is whole, scratches with sharp edges that come before dents, bare metal that shines, and with "Rough surfaces" creases that
        catch the light. All of it comes from the two pictures that the game has for each car, new and damaged, and its value of the damage
  - [x] Lamps, fire and sparks light what is near them ("Brake lights and fire", on by default but on small ARM boards). `port/game/Lamps.cpp` finds them for each picture, the 24 nearest go to the shaders with
        the values of the shadows. A list is enough: the cars of the game have one brake lamp each and no headlights, and its nitro has no flame. No shadows. They are drawn 1.3 times as bright (`SHINING`), so what is brighter than white glows. Eight burning cars cost 0.03 ms on an RX 9060 XT at 1920x1080
  - [x] Pictures mixed over time ("Flicker", on by default but on small ARM boards). Each picture is drawn moved by up to 0.3 pixels and mixed with those before it (`port/src/temporal.glsl`), which are read from
        where everything was then: a map with the way of each pixel comes from the depth and the camera, and from the matrices of cars and loose things, now and in the last picture (`port/game/Temporal.cpp`).
        Leaves, branches and fences have their own way in it. Grass, smoke, dents and the bones of drivers but the first do not.
        Measured at 60 pictures a second against pictures with 2x2 supersampling: a third less flicker while driving (forest, pit), there with 71 to 74 percent of the fine detail instead of 84; with a camera
        that hardly moves the error is 28 percent smaller and all detail stays. About 0.6 to 1 ms on an RX 9060 XT at 1920x1080 in OpenGL.
        Checked: all kinds of track and splitscreen, OpenGL and Vulkan the same but for single pixels; with it off no pixel changes; 15 of 15 recordings equal with it on and off; ASan and UBSan clean. Not checked:
        a Raspberry Pi, Windows.
  - [x] The race drawn smaller and made larger over time ("Drawn size" 2/3 and 1/2, the old "Supersampling" is its 2x2). The viewports of the race become smaller (`SetSceneSize`), the step that mixes the pictures writes them at
        the full size, and glow, gauges and texts come after that. Own code, nothing of FSR. In a forest at 3840x2160 with everything on an RX 9060 XT needs 17.7 ms for a picture, 13.0 with 2/3 and 11.0 with 1/2
        (OpenGL). While driving at 1280x720 the picture has 0.54 and 0.52 of the fine detail of 2x2 supersampling, 0.71 at full size, and one of half the size that is stretched 0.40; its error is no smaller than that of the
        stretched one. A Raspberry Pi 4 gets slower with it (17 pictures a second instead of about 30 at 1280x720), as the passes for it cost more than they save.
        Checked: all kinds of track and splitscreen in both renderers; the original look does not change; 15 of 15 recordings equal with it on and off; ASan and UBSan clean. Not checked: Windows.
  - [x] Frozen lakes ("Materials"): nearly all ice of the game is one. It was white all over, now it is dark and clear with cracks and clouds of bubbles at several depths, frost where its texture is bright, and slight waves that
        break the sun in it (`AddIce` in `port/src/surfaces.glsl`). No cost that could be measured on an RX 9060 XT at 1920x1080. Not checked: Windows, weak computers with "Materials" on
  - [x] Ice, wet road and metal floors mirror what is on the screen ("Reflections: Also on the ground", on by default but on small ARM boards). The ray is followed over the map of the movement, which has the distance of
        each pixel, to its place in the last picture (`FindOnScreen` in `port/src/surfaces.glsl`). What is not on the screen comes from the cube of the surroundings as before. So the underside of what is seen from above, and
        what is beyond the edges, are not there. It changes 12 of 48 tracks at the start, 6 with ice and 6 stunt arenas. 0.4 to 0.7 ms at 1920x1080 on an RX 9060 XT.
        Checked: both renderers, splitscreen, the race drawn at half size, all tracks, 15 of 15 recordings with it on and off, the original look does not change, ASan and UBSan clean. Not seen yet: a wet road; not checked: Windows.
  - [x] Lakes and brooks mirror what is around them (part of "Reflections: Also on the ground"). The game shows a picture of the sky in them that it makes while loading. Now the waves of the game bend what is mirrored from
        the screen, or from the cube of the surroundings where that is not on it, more of it the lower the camera looks; the ground shines through where the water is not deep, the edge is soft, the sun glitters, and
        trees throw shadows on it (`WATER` in `port/src/surfaces.glsl`). 10 of the 20 track models have water; none uses the textures of wet road that are in the archives. 0.2 to 0.6 ms at 1920x1080 on an RX 9060 XT with
        half of the picture full of water. Checked: both renderers, half and double drawn size, without the smoothing and without "Light", all tracks, 15 of 15 recordings with it on and off, the original look does
        not change, ASan and UBSan clean. Not checked: splitscreen beside water, Windows.
  - [x] The shadows of cars in the derbies and stunts are no longer nearly black. How much brighter the sun is than the shade is measured in the painted light, and there the painters made it 3 to 5 times:
        now at most twice (`MOST_SUN` in `port/game/Shadows.cpp`). The other tracks change by 11 of 255 at most
  - [ ] Seen by nobody yet: the effects since 0.2.2 on a real Windows PC, on cards of NVIDIA and Intel, and on graphics that are built into the processor. All were made and measured on one Radeon under Linux
  - [x] Defaults for three kinds of computer (`port/src/Cards.cpp`), as laptops got everything that a fast card can draw. Vulkan tells whether there is a graphics card, graphics built into the processor or only
        the processor itself; with the first two, OpenGL is asked which one draws. 15 to 33 ms, only while some options were never chosen. Tested with made-up lists of chips and screens. **Not measured on
        real built-in graphics:** what to leave out there was chosen by what costs most on a Radeon RX 9060 XT
  - [x] Deep ground ("Rough surfaces: Deep", on by default but on small ARM boards). For loose ground up to 35 m away each pixel follows its ray through the heights in 12 steps, with 5 more towards the sun for the shadows
        of the lumps (`GetBumps` in `port/src/surfaces.glsl`). Heights are the brightness of the texture, a little soft: 8 cm for gravel, mud and sand, 4 for snow, 2 for tarmac, none for ice, grass and
        all else, told by the names of the textures, so it needs "Materials". The next point has the rest.
        Only seen: wheels and grip stay the same. About 0.1 ms at 1920x1080 on an RX 9060 XT. While driving the pictures change by 15 percent more from one to the next in the pit, as before in the forest. Checked: both renderers,
        splitscreen, half size, without "Light" and the smoothing over time, normal and roughness maps of a player, all tracks, 15 of 15 recordings with it on and off, the other choices look as before, ASan and UBSan clean. Not checked: Windows.
  - [x] Depth for walls, roofs, things and all ground, not only loose ground (the same choice, no new one). A table of parts of texture names says how deep each is, from 1 to 8 cm, and whether bright mortar lies deeper than
        the stones (`FindRelief` in `port/src/Materials.cpp`). Parts of buildings that are not in it get 1 cm. The tread and rims of the tyres have 1.5 cm and count small differences twice, as they are nearly black. The path tracer has it as well, for what the camera sees and not in mirrors or for light thrown back
        (`GetDeepSurface` in `port/src/path.glsl`). Not there: shadows of the lumps with path tracing, and edges of walls stay straight.
  - [x] Ruts ("Rough surfaces: Deep, with ruts", on by default but on small ARM boards), new as well. Each wheel presses into a height map of the ground (`port/game/Ruts.cpp`), in tiles of 8 m with a point every 6 cm that are kept
        for the whole race. The card has the 128 m around each camera (`GetRut` in `port/src/surfaces.glsl`). About 0.1 ms. Only loose ground: not grass, tarmac or ice. Not there: ruts more than 52 m away, and a bridge shares
        those of the road below it. Checked: both renderers, splitscreen, half size, in the rain, without each of the other effects, all tracks, 15 of 15 recordings with it on and off, "Deep" looks as before, ASan and UBSan
        clean. Not checked: Windows, the replay of a race.
  - [x] Light by place ("Light: Realistic, by place", on by default but on small ARM boards), new as well. What moves had the same light from the sky on the whole track, so hay in a barn shone. While a track is loaded,
        `port/src/LightProbes.cpp` follows 64 rays from each of two heights above every 4 x 4 m of ground through the triangles of the track, on all cores: 20000 to 51000 places in 0.5 to 1.6 s on 16 threads, so nothing is
        kept in a file. A thing gets the values of its middle in three constants, as a part of what an open field gives. No time of the card. Trees are three crossed planes, colours go by the kind of surface, and drivers
        keep the old light. A large thing has one light for all of it: the doors of the barn are a little darker than its wall. The track itself keeps its painted light. Checked: both renderers, splitscreen, half size,
        in the rain, without each of the other effects, all tracks, 15 of 15 recordings with it on and off, ASan, UBSan and (the rays alone) TSan clean. Not checked: Windows, computers with few cores.
  - [x] Dirt on the cars ("Dirty cars", on by default but on small ARM boards), new as well. `port/game/Dirt.cpp` counts how far the wheels of each car roll over which ground, and `GetDirt` in `port/src/surfaces.glsl` makes
        patches of mud, sand and snow from that. Less than 0.1 ms. Not dirty: windows, parts that have come off, and drivers. The dirt is the same on both sides, whichever wheels were in the mud. Checked: both renderers,
        splitscreen, half size, in the rain, without each of the other effects, all tracks, 15 of 15 recordings with it on and off, off looks as before, ASan and UBSan clean. Not checked: Windows, the replay of a race.
  - [x] Dirt that starts with a few spots, grows over a long race, wears off slowly and is washed off by puddles and water, at the wish of the owner. The wheels have an amount of their own: soon there, never thick
  - [x] No more stutter with all effects in 4K: the card needed 19 to 24 ms for a picture. "Drawn size: Automatic" now finds a size that is fast enough with OpenGL and Vulkan too (`DrawnSize.h`), and the pace no
        longer tries to finish each picture first when the card is too slow for that, which cost some late pictures each time. Half a minute in the forest at 3840x2160 on a Radeon RX 9060 XT, in real time without a
        screen: 60.0 pictures a second and 1 late one instead of 36.7 and 527 with Vulkan; 60.0 and none with OpenGL
  - [x] A race that a person drove can be drawn again, step by step the same (`FO_RECORD` and `FO_PLAY` in `port/game/Replay.cpp`)
  - [x] No more hitches of 20 to 50 ms with Vulkan when an effect is seen for the first time after an update: during a race a thread makes the pipelines, and a new thing comes a few pictures later. 50 seconds in the
        forest without saved shaders: no late picture instead of 5
  - [x] The ground keeps its effects further away, as the owner saw them end close to the car: ruts up to 118 m instead of 52, depth 100 instead of 35, small bumps 220 instead of 60. No time that could be measured,
        16 MB more for the map of the ruts
  - [x] Mud and snow on the wheels turn with them. The pattern stood still in the car and the wheels turned under it, after 0.4.1
  - [ ] The first race after an update has a hitch of 0.4 s with OpenGL, while the driver compiles the shaders
  - [x] Another time of day ("Time of day", off by default), new as well. Each track has three suns and skies in its files, but painted light only for the second. `port/game/Daylight.cpp` turns the painted light into that of the first:
        rays to both suns (`port/src/LightProbes.cpp`) tell what each vertex and each place of the light map had and gets, and the colours change by that. Leaves, plants and far trees get one factor for all. 0.2 to 1.2 seconds while loading
        on 16 threads. A dark sky gives back half of what it takes away, or a forest is black. Checked: all tracks are drawn, the recordings are equal with it, both renderers. The third sky and one that changes with each race are choices too, checked with four races in a row. Not yet:
        Windows, a computer with few cores.
  - [x] Lamps of the stadiums and streets at dusk and dawn, new as well: the game has their posts, but no light. `port/game/TrackLamps.cpp` finds the glass by the part of the texture that is on it (16 of the 48 tracks have some, 14 to 61
        heads; dark under a clear sky), the 10 nearest light the ground and the cars, all have a glare, and a head that was knocked away is dark. Less than 0.1 ms. They throw no shadows.
  - [x] Rain ("Weather: Snow and rain", an extra, never on by default) on all tracks but the winter ones, new as well. Drops come from the same grid as the snow and are streaks that lean with the speed of the car
        (`port/game/Weather.cpp`). Clouds take half of the sun, the colours get greyer in the last step of the picture (`port/src/glow.glsl`). The ground is darker under a film of water, with puddles where it is flat and
        rings around the drops (`RAIN` in `port/src/surfaces.glsl`); both mirror what is around them. Grip stays the same. 0.8 to 1.5 ms at 1920x1080 on an RX 9060 XT. Drops lie on paint and windows and some run down where it is
        steep (`GetDrops`, less than 0.1 ms); far away they fade out, as they would only flicker. Not there: spray behind the wheels, drops that the wind of the ride moves, dry ground under roofs. Checked: both renderers, splitscreen, half size, without each of the smoothing over time, "Light", dynamic shadows, reflections and "Materials", all tracks, 15 of 15 recordings with it
        on and off, the other choices look as before, ASan and UBSan clean. Not checked: Windows.
  - [x] Falling snow ("Weather: Snow in winter", on by default but on small ARM boards), new: the original has none. The air around the camera is a grid with one flake in each cubic meter, whose place comes from the numbers of
        its cell and the time of the race (`port/game/Weather.cpp`), so nothing is kept, replays have the same flakes and the game's random numbers are not touched. The ground finds the flakes above it by the same numbers for
        their shadows (`GetSnowShade` in `port/src/surfaces.glsl`). Less than 0.1 ms at 1920x1080 on an RX 9060 XT, and about 0.15 ms of the processor for each player. It also snows under roofs. Drawn at less than the size of the
        screen the flakes are weaker and leave faint trails. Checked: both renderers, splitscreen, half and double drawn size, without the smoothing over time, "Light" and the dynamic shadows, all tracks, 15 of 15
        recordings with it on and off, the original look does not change, ASan and UBSan clean. Not checked: Windows.
  - [x] Clouds with a body ("Air: Sunbeams, clouds", on by default but on small ARM boards). The original draws two flat pictures above each other. The picture of a sky is now a map of its clouds: the more of one there is, the
        thicker it is, and each pixel follows its ray through that in 18 steps, with 3 more towards the sun for light and shade (`CLOUDS` in `port/src/surfaces.glsl`, `port/game/Clouds.cpp`). Places, colours and wind are
        those of the original. Cars and water still mirror the flat ones. About 0.2 to 0.7 ms at 1920x1080 on an RX 9060 XT, up to 0.9 when most of the picture is sky. Checked: both renderers, splitscreen, half size,
        without the smoothing over time and without "Light", all tracks, 15 of 15 recordings with it on and off, the original look does not change, ASan and UBSan clean, flicker as before. Not checked: Windows.
  - [x] Sunbeams ("Air", on by default but on small ARM boards). The way from the camera to each pixel is followed through the shadow maps of the track in 24 steps, at half the width and height (`port/src/air.glsl`); what is in
        the sun becomes a thin haze that shows most towards the sun. Air that is in the sun all the way stays nearly clear, so open tracks hardly change. Shadows of cars are not in it. 0.5 to 0.6 ms at 1920x1080 on an
        RX 9060 XT. Checked: both renderers, splitscreen, the race drawn at half size, without the smoothing over time, all tracks, 15 of 15 recordings with it on and off, the original look does not change, ASan and
        UBSan clean. Not checked: Windows.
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
- **Path tracing**, a renderer of its own for cards that can follow rays, beside those that draw what the game draws. It takes the scene of the game itself, only menus and gauges come from the calls of the game
  - [ ] The noise: the picture grains and flickers while driving, the owner finds it far too much. The next thing to do
  - [x] The start: device, window and a first compute shader, straight on Vulkan 1.3 (`PathRenderer.cpp`), at first only with `FLATOUT_RENDERER=2`.
        Checked on a Radeon RX 9060 XT with the validation layers: no message with and without a window, while the window changes its size, fills the screen and is minimized; OpenGL takes over where nothing
        can be shown; ASan and UBSan clean; the other renderers and the 15 recordings as before; the Windows build opens it under Wine, its picture was not seen. Not checked: other cards, a real Windows PC
  - [x] Memory in blocks, copies to the card, all textures of the game in one table for the shaders, and with `FLATOUT_STATS` the time of the card for each pass (`PathMemory.cpp`). The picture is a wall of
        these textures. Checked: races on all tracks with the validation layers, no message; the same picture to the bit with tiny blocks and a card that is waited for all the time, ASan and UBSan clean
  - [x] Menus and gauges (`PathPanels.cpp`): the draw calls without perspective, with the textures from the table. Sun and lens flares are left out, as the renderer will make its own. Checked: equal to the bit
        with what the other Vulkan renderer draws of them in races on four kinds of track; the menus up to the choice of a race look the same side by side; all tracks with the validation layers, no message;
        ASan and UBSan clean. 0.02 ms at 1280x720 on an RX 9060 XT. Not seen: the menu in a race
  - [x] The track through rays (`PathScene.cpp`, `PathWorld.cpp`), still without light: ground, buildings, trunks and branches. 78000 to 525000 triangles, a tree of 8 to 56 MB; the first hit with 4 rays a pixel takes 1.7 ms at 1280x720 in the
        forest. The outlines lie where OpenGL has them, to a quarter of a pixel; all 48 tracks with the validation layers, no message; ASan and UBSan clean; the same picture from run to run
  - [x] Leaves and grass. The leaves are pictures that the game turns to the camera; here they turn to each ray, so shadows and bounced light will find whole leaves too. 267 to 49000 pictures a track. All tracks with the validation
        layers, no message; the forest at 1280x720 with 4 rays a pixel now 3.0 ms. The grass does not move in the wind yet
  - [x] Cars and loose things. Each shape has a tree of its own and is put into the scene anew for each picture: 349 to 581 shapes, 656 to 5347 things a track, 0.6 ms of the processor and 0.15 ms of the card. The forest at 1920x1080 with 4
        rays a pixel now 10.4 ms.
  - [x] Dents: the tree of a shape is built again when the game has bent it, and damaged paint shows
  - [x] Drivers, at the wheel and in flight, and wipers: bent for each picture, their trees are built together in 0.4 ms
  - [x] Light: sun and sky with soft shadows, two bounces, the brightness follows the picture as eyes do. The painted light of the track is taken out of its colours. Rough and shining materials, car paint, glass
  - [x] The scenes of the menus, splitscreen, and the choice in the settings, only with a card that can. Checked: chosen in the dialog and started, not offered without such a card, OpenGL takes over when it is gone;
        all tracks with the validation layers, ASan and UBSan clean, 15 of 15 recordings equal. Not checked: other cards, a real Windows PC, how a replay looks
  - [x] What the camera sees in each pixel, and where that was in the last picture, also for cars, wheels and drivers. The noise filter will need it. Checked by the distance that the last picture had there: it is
        the same but for what was behind something, thin poles, leaves and grass; cars turn red when their motion is left out on purpose. 1.0 to 1.2 ms at 1280x720, drawn with `FLATOUT_SEE`
  - [x] One path for each pixel instead of four, mixed with the light that the last 16 pictures had at the same place. Four times as fast in the forest: 14 instead of 53 ms at 1280x720, 30 instead of 117 ms at 1920x1080.
        What stays in view is calmer than before; what was just hidden, leaves and edges have more noise until the next two steps
  - [x] A noise filter: neighbours that see the same thing share their light, in five passes. Shadows get soft edges by how far away is what throws them, and old light goes when the new picture says that it is wrong.
        2.0 ms at 1280x720, 4.6 ms at 1920x1080
  - [x] Smooth edges, leaves and grass: each picture looks through another place of the pixels, and eight of them come together along the motion. While the camera stands a picture differs from the next by 2 of 255 instead of 17.
        0.3 ms at 1920x1080. A fence with something behind it is still blurred while driving
  - [x] "Drawn size" 2/3 and 1/2 for the path tracer too: fewer rays, and the step that smooths edges makes the whole size. The forest at 1920x1080 takes 17 ms at 2/3 and 10 ms at 1/2 instead of 36, on an RX 9060 XT.
        2/3 looks nearly the same, at 1/2 edges that come into view have steps
  - [x] Paths end early where little light comes back (Russian roulette): the forest at 1920x1080 drawn at 2/3 takes 12 ms instead of 17
  - [x] Light of the lamps with real shadows: brake lights, burning engines, sparks, and at dusk each glass of the stadium and street lamps. One of them is picked for each path by how much light it gives there. The time of day can be
        chosen here too. By day at most 0.15 ms, in the evening 1.6 ms at 1920x1080 drawn at 2/3
  - [x] The lamps themselves: brake lights and the lamps of the stadiums and streets glow, also in windows that mirror them. 0.1 to 0.2 ms
  - [x] Flames, glowing splinters and sparks are seen too: flames turn to whoever looks, sparks are streaks along their way as the camera saw it. No engine burned in the recorded derbies, so the flames were
    looked at in a test build that lights every engine
  - [x] 60 pictures a second in whole races on an RX 9060 XT at 1920x1080 drawn at 2/3, with all effects: behind a computer opponent 99 of 100 pictures take at most 16 ms of the card in the forest, 10 on the race track and in winter,
    and 15 in the gravel pit and the derby (these two before the last improvement). Where only little light comes back, few paths ask for the sun and count for the others
  - [x] "Drawn size: Automatic", the standard: the path tracer measures the card and draws the race larger or smaller (`DrawnSize` in `port/src/PathRenderer.cpp`), without a jump, as the light of the pictures before is kept. So the forest in the
    rain, too slow at 2/3 (99 of 100 pictures in 19.3 ms), stays at 0.56 to 0.66 (15.5 ms), and the race track is sharper than before at 0.84 to 0.94. Not checked: other graphics cards
  - [x] FSR 3.1 by AMD (MIT licence, `port/src/Upscaler.cpp`) instead of the own step that made the small picture large. Against pictures with 32 to 48 paths a pixel, while driving at 1920x1080: at 2/3 the likeness (SSIM) is 0.57 instead of 0.48
    in the forest, 0.67 instead of 0.62 in snow and 0.80 instead of 0.76 in the gravel pit, and fine detail is nearly twice as strong. At the full size it is better too, 0.83 instead of 0.79. It takes 0.7 ms on an RX 9060 XT, 0.45 more than before.
    The sharper picture showed that the noise filter made fields of dots out of single bright paths: now each pixel asks other neighbours
  - [x] FSR 4.1.2 as a choice on Windows (`port/src/Fsr4.cpp`), as AMD only has it as a library for Windows. Against the same pictures, at 2/3 of 1920x1080 on an RX 9060 XT, the likeness is 0.60 instead of 0.59 with FSR 3.1 in the forest,
    0.82 instead of 0.80 in the gravel pit, 0.82 instead of 0.78 on the race track and 0.69 instead of 0.67 in snow, it flickers 6 to 16 % less, and takes 0.95 ms instead of 0.67. Measured with the build for Windows under Wine, not yet on Windows
  - [x] Lakes and puddles: waves, the sun and the shore in them, and the ground shows through where they are not deep. At most 0.2 ms at 1920x1080 drawn at 2/3. Some grain in the waves while driving
  - [x] Frozen lakes, which is nearly all ice of the game: one sees into it, with cracks and clouds of bubbles at several depths, frost where its texture is bright, and it mirrors what is around where it is clear
    (`AddIce` in `port/src/path.glsl`). There is nothing under the ice in the tracks, so the depth is made up. With the snow 0.2 to 0.3 ms at 1920x1080 drawn at 2/3
  - [x] Falling snow, the same flakes as in the other renderers, each with its own light
  - [x] Smoke, dust, splashes, dirt and splinters: they hide what is behind them, and each one gets its own light from the sun, the sky and the lamps. Nothing without them, 0.2 to 0.9 ms in thick dust at 1920x1080 drawn at 2/3. They throw soft shadows on what lies behind them towards the sun, up to 40 meters away (`GetSunThroughSmoke`): 0.05 to 0.43 ms at 1280x720 at the full size
  - [x] Puddles that differ in each race: place, size, how much water and how fast they fill, and some stretches of a track are wetter (`PortGetPuddles` in `port/game/Splashes.cpp`). The wheels throw water out of them, in all renderers that show puddles. A replay has those of its race
  - [x] The loose pieces of the port and broken glass throw shadows and shine, and tyres leave marks on the ground. Less than 0.1 ms
  - [x] Rain ("Weather: Snow and rain"): one grey ceiling of clouds, a weak sun with wide soft edges of the shadows, drops with their own light, a film of water on what lies flat, and puddles with rings that mirror what is around
    (`AddRain` in `port/src/path.glsl`). 1.5 to 3 ms at 1920x1080 drawn at 2/3, about 1 ms of it for the wet ground and 0.4 for the drops. Nothing without rain
  - [x] Mud and snow ("Dirty cars") and drops in the rain on the cars, as in the other renderers, also on the windows (`AddCar` in `port/src/path.glsl`). No cost that could be measured. Not in what is mirrored
  - [x] Sunbeams ("Air") between trees and houses: one ray to the sun from the air in front of every fourth pixel, and the mean of 16 (`AIR` in `port/src/path.glsl`). 0.2 to 0.4 ms at 1920x1080 drawn at 2/3. In the rain what is far away
    fades into grey
  - [x] Leaves towards the sun are brighter and of a stronger colour, as the light comes through them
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
- **Other systems**: more ARM machines, then consoles such as Wii and PSP, which need other renderers and, for the Wii, the other byte order
