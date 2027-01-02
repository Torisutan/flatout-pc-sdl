# How the port works

## Folders

| Folder | Content |
|---|---|
| `src`, `include` | The game from the decompilation, changed as little as possible, so that later versions can be merged (branch `upstream`) |
| `port/include` | Headers with the names of Windows, Direct3D 9, DirectInput 8 and Winsock, only what the game uses. `compat.h` comes in front of every file of the game |
| `port/src` | What stands behind those names. A renderer is a class behind the interfaces of `d3d9.h` |
| `port/game` | Parts of the port that know the classes of the game: `Replay.cpp`, `SplitScreen.cpp`, `Missing.cpp` |
| `third_party` | Lua and zlib in the versions of the exe, and the libraries of the port |
| `port/windows` | For the build for Windows: what needs its real headers, the manifest and the settings for MinGW |

Two scripts of the game are in `flatout.exe` and not in the archives. The port reads them from the exe of the player.

`port/src/Folders.cpp` finds the game: `--data` or `FLATOUT_DATA`, else the folder the player chose last, the current one, that of the program, and those of Steam. The first one with
all archives of `filesystem.ini` and `patch.ini` and the exe of version 1.1 is taken. Without `filesystem.ini` it can be the version of GOG, which has all files loose in `data`: the game reads them from there itself when no archive is open. That folder is the current one and only read. `Savegame` and `Screenshots` go to `--user`,
`FLATOUT_USER` or `~/.local/share/flatout-sdl`. Saved games in the folder of the game are copied there at the first start. Replays use the folder of the game for both.

## Numbers

The original sets the x87 to single precision, so every operation is rounded to 24 bits. The port calculates with SSE in single precision
and does not let the compiler merge or reorder operations. All recorded races are bit-identical to the original with gcc at `-O0`, `-O1`,
`-O2` and `-O3`, with clang and with the address sanitizer.

What the source of the decompilation doesn't show, because its compiler does it by itself, has to be written down in the port:

- **Order of sums.** Visual C++ chose the order of three and more terms at each place. `Dot` adds x last, `LengthSquared` z last, and there are
  forms like `DotLastY` for the other places. The order comes from the exe.
- **Casts.** The game was built with `/QIfist`: a cast to an integer rounds to the nearest number. The port writes `(int)(Rounded)value`.
- **Sine, cosine, arc tangent.** The x87 gives them with 64 bits and rounds only in the next operation. `Extended` in `port/include/exact.h`
  does the same. A result that the exe stores first is a plain `float`.
- **Constants.** Many are results of a calculation and one bit away from the short number, so the port has the calculation: `1.8f * 1.8f`.
- **Random numbers.** `GetRandomFloat(3)` rounds once, `GetRandomFloat() * 3.0f` would round twice.

| Tool | Finds |
|---|---|
| `tools/fp/x87.py EXE ADDRESS` | the formulas of a function of the exe, with the order of the operations |
| `tools/fp/constants.py EXE FLATOUT` | constants that are slightly off (needs a build with `-O0 -g`) |
| `tools/rounded.py BUILD` | casts without `Rounded` |
| `tools/overlap.py FLATOUT` | globals that are members of another object in the exe |

They are worth running after each sync with the decompilation.

New memory is filled with zeros, because the simulation reads members that were never set (bug 4 in [RETAIL_BUGS.md](RETAIL_BUGS.md)).

## Rendering

The game draws with Direct3D 9 and with effect files of D3DX (`data/shader/*.sha`). The port has both, as far as the game uses them:

| File in `port/src` | |
|---|---|
| `Resources` | textures, buffers and the adapter, the same for every renderer |
| `Effect.cpp` | reads the effect files and sets their states |
| `ShaderCode` | the assembly of the shaders (`vs.1.1`, `ps.1.1`) as a list of instructions |
| `Pictures` | picture formats, with reading and writing of DXT |
| `GlRenderer.cpp`, `GlShader` | OpenGL 3.3, or 3.1 with samplers. Only these files know OpenGL |
| `surfaces.glsl`, `Surfaces.cpp` | The shaders of the options for the picture, one source for OpenGL and Vulkan. They take the place of the translated ones for the ground, walls, trunks, loose things and cars. Only soft smoke and the holes in shadow maps are still added to the translated ones, by `GlShader` and `SpirvShader`. After a change run `tools/shaders.sh` |
| `GpuRenderer.cpp`, `SpirvShader` | Vulkan with the GPU interface of SDL. Only when chosen, and OpenGL takes over when there is no Vulkan. `FLATOUT_GPU_DEBUG=1` turns on the checks of SDL |
| `PathRenderer.cpp`, `PathMemory`, `PathPanels`, `PathWorld`, `Vulkan` | A path tracer, straight on Vulkan 1.3 with ray queries. Of the draw calls of the game only those whose projection has no perspective are used; the triangles, materials and cameras of the world come from `port/game/PathScene.cpp`, and rays find them in a tree on the card. `FLATOUT_RENDERER=2` or "Path tracing" in the settings starts it, which is only offered with a card for it (`PortCanFollowRays`), OpenGL takes over when the card cannot follow rays. With `FLATOUT_GPU_DEBUG=1` the validation layers of Vulkan check it, when they are installed. `FLATOUT_SEE=1` to `5` shows what the camera sees as colours: normals, colour, roughness and mirrors, motion, and whether the last picture had the same thing where the motion leads (green). Its shaders are made by `tools/shaders.sh` too |
| `NullRenderer` | draws nothing, for comparing the simulation |

A new backend is a class behind `IDirect3DDevice9` that gets the shaders as instructions. The OpenGL one only uses what OpenGL ES 3.0 has too, but for the anisotropic
filter and compressed textures. The game also has effects for cards without pixel shaders (`emu_*`, `fix_*`), which the port does not read yet. They could help on consoles.

What differs between Direct3D 9 and OpenGL and is easy to get wrong:

- The middle of a pixel is at a whole number in Direct3D 9, so everything moves by half a pixel.
- Pictures are drawn upside down, so that the first row in memory is the upper one. This makes render targets right without exceptions, and it turns the winding around.
- `D3DXFX_DONOTSAVESHADERSTATE` keeps shaders and constants out, all other states of an effect are restored at its end.
- Vertices with `POSITIONT` are in pixels and skip the vertex shader.
- Constants of pixel shaders 1.x are cut to -1 to 1.
- A mode of the display is only the size of the picture. It is scaled to the window, always 4 to 3 as in the original.

## Sound

The game uses FMOD 3. `Sound.cpp` has the functions that the game calls and a mixer behind them, `SoundData` reads WAV, Ogg Vorbis and the FSB banks with
ADPCM (the music is in one or the other, depending on the edition). Only `SoundDevice.cpp` knows SDL: another platform needs `OpenSoundDevice`, which calls
the mixer for samples, and `CloseSoundDevice`.

How FMOD behaves was measured with `tools/trace/soundprobe.py`:

- The gain of each side is a whole number of 256: `(int)(16 * sqrt(pan))` on the right and with `255 - pan` on the left, times the volume of 255.
- 3D sounds: the volume is `(int)(255 * minDistance / distance)`, the pan `128 + (int)(128 * s)`, where s is the part of the direction that goes to the right.
- Doppler: the pitch rises by (distance a second ago - distance now) / 340, with the relative speed. For fast sounds close by that is not the real effect.
- With several listeners the nearest one counts and the sound is in the middle.
- A new level is reached within 128 samples at 44100 Hz. Stopping and pausing have no ramp.
- A channel handle contains a counter, so one of an old sound does nothing. Without a free channel the one with the lowest priority is taken, never a reserved one.

Without a sound device, and in replays, sounds advance with the clock of the game. `FO_SOUND=file` writes the sound of a replay as 32-bit floats for two sides, at the
rate in `Savegame/device.cfg`. The port starts with 44 kHz, the original with 22 kHz and a dialog to change it.

## Comparing with the original

`tools/trace` records a race of the original under Wine. The port records the same race with the same variables:

```
FO_SCRIPT=tools/trace/race.lua FO_INPUT=tools/trace/input.txt FO_FRAMETIME=40 FO_STEPS=1600 FO_TRACE=port.bin flatout --data FOLDER_OF_THE_GAME
tools/trace/compare.py original.bin port.bin
```

The game writes into its folder (`Savegame`), so a copy is better for this. `tools/trace/test.sh` does all that for a folder of recordings.

`FO_WHEELS=file` writes a second file with what the bodies do not show: axes, place, angle and turning speed of every wheel, its contact with the ground, load and
force, and length and speed of its spring. `compare.py --wheels` compares two of them, and `test.sh` does so for every `trackN-carC-Fms.wheels` next to a recording.

To find where two races part, `tools/trace/watch.py` (port, in gdb) and `FO_WATCH` (original) save the memory behind the arguments of chosen
functions at every call, and `watchdiff.py` shows the first call that differs.

`FO_RACES=3` instead of `FO_INPUT` drives three whole races by itself, with results, replay and the way back to the menu, and writes the states of the race menu
and the memory in use to the log. This finds what only happens at the end of a race or after many of them. `FO_DRIVE=1` only drives the car, in a game started as
usual: that is how two instances finish a race in the network. In splitscreen it drives both cars.

## Network

The game talks UDP through Winsock 2. `port/src/Sockets.cpp` has the functions that it calls, `Udp.cpp` below it is all that knows the sockets of the system.
Between them is `Tunnel.cpp`: encrypted connections, over IPv4 and IPv6. `Tunnel.h` describes the packets.

- Games are found with broadcasts on port 23757, the race runs on port 23756. A broadcast goes to every network of the machine; Windows takes one of them.
- Messages are structs, sent as they are in memory. Visual C++ starts a new byte when a bit field does not fit into the rest of the last one, gcc and clang do not:
  `unsigned char : 0` in the struct does it for all. Nearly every message has its length in the constructor, compare it with `sizeof` minus 2.
- The game only knows IPv4. A machine behind a tunnel gets a made-up address in 240.0.0.0/4 (`PortIsTunnel`), and what is sent there is sealed. These addresses mean nothing to others: the host gives them `PORT_NOWHERE`
  instead, so they never reach each other and the relay of the original goes over the host.
- `port/src/ListServer.h` describes what the game and `flatout-server` say to each other. The server is the host of a tunnel too, so all of it is encrypted, and the handshake proves the address of who asks. It goes
  through the socket of the race, over IPv4 and IPv6, because the routers open the way for that one. Only the empty packet with which a host opens its router for a visitor is outside.
- When two sides do not find each other within 1.5 seconds, the server passes the packets of their tunnel on, still sealed for the other side: for `Tunnel.cpp` that is one more way to the same host. The direct way
  is tried on, and taken as soon as it works. When it breaks for 0.7 seconds, the packets go over the server again.
- Each machine simulates its own car at once and the cars of the others from their last state until now, so nobody waits for the network, and a late packet only shows when a driver does something new. The original sends
  20 states in a second. Here there are 50 with up to four players, 30 to 40 with more (`GetCarInterval`); `Settings.Network.FrameSendInterval` in `options.cfg` has the last word when it is not the 50 (ms) of the original.
- The encryption is the Noise handshake `NK_25519_ChaChaPoly_BLAKE2b` (`Cipher.cpp`). `ninja tunneltest` builds a test with published values, repeated, damaged and forged packets, `ninja servertest` one for a running `flatout-server`.
- The port and the original can play together. A test on one machine needs two network namespaces, with a default route each, because the original sends to 255.255.255.255.

## Compilers

- `wchar_t` has 16 bits (`-fshort-wchar`) and the wide functions of the system have 32, so `compat.h` has its own.
- The game moves objects with strings as plain memory. A string class with a pointer into itself breaks that, therefore the old string of
  libstdc++ is used.

Files of the game are read with casts at places that are not aligned. x86 does not mind, except where a compiler takes SSE for a `Matrix`: copy those with `memcpy`.
Processors that cannot read an unaligned integer (PSP) will need more. `-fsanitize=alignment` finds the places, reports about `ObjectNode` are harmless: trees do not have its matrix.

## Controllers

`port/src/Joysticks.cpp` is DirectInput for the game, made with SDL. The game itself keeps its settings, bindings and force feedback.

- Replays (`FO_INPUT`) open no devices.
- A gamepad always has the same axes and buttons, whatever its maker. The triggers rest at 10000 and go to -10000, as the game expects of pedals.
- The game makes its own bindings from `BuildActionMap`, for which DirectInput had a database of devices. The port has one list for gamepads and three for other devices, by the number of their axes.
- The game asks for a saturation of 95000 of 10000. DirectInput refuses that, and so does the port.
- Different from the original: the cross works as the arrow keys, and the button of `CONTROLLER_BUTTON_A` is also bound to `CONTROLLER_BUTTON_START`. Without these the menus need the keyboard.
- A gamepad has no force to push with. Hits go to its heavy motor and rough ground to the light one; spring, damper and constant force are left out.

## Settings dialog

The dialog of the original for display, sound and language is driven by the game's own code (`src/Setup.cpp`). `port/src/Dialog.cpp` is what it needs of Windows: the items with their content,
drawn as a list. It leaves out what means nothing here (display adapter, refresh rate, speakers, hardware sound).

- The check box for triple buffering is one for the full screen. It keeps its place in `device.cfg`.
- The resolution suggested at the first start is the largest that fits the desktop. The original suggests 1024 x 768.
- "Direct Sound" is SDL. A `device.cfg` with a sound driver that does not exist opens the dialog again, as in the original.
- The font of SDL only has western letters, others lose their accents.

## Window

The original loses its full screen when another window gets the focus: the game stops and a race is paused. The port tells the game the same (`WM_SIZE` as for a minimised window), in a window too, and is
silent meanwhile. A network game goes on, as others would have to wait. Alt+Enter changes between window and full screen, which has the size of the desktop; the picture keeps its shape.

## Films

The game reads the AVI files and plays their sound itself. `port/src/VideoDecoder.cpp` only decodes the pictures. They are VP3, which libtheora decodes as Theora: it gets the tables of VP3
as a setup header, and every frame gets the bits in front that Theora has and VP3 does not. Films are not shown in replays, without a window, or with `FLATOUT_NO_VIDEO=1`.

## 64 bits

The same code builds with pointers of 32 and 64 bits, and both give the same race, picture and sound. What needed care:

- `long` has 32 bits on Windows. The game's code says `int` now, except in the structure of zlib.
- Numbers that hold an address with flags in its lowest bits are `uintptr_t` (`NodeBox`, `ShapeEnd`, `ShapeLink`).
- Five structures were read from files with room for a pointer: `VisibilitySet`, `SectorBox`, `SectorGroup`, `LanguageNames` and `PhraseTable`. The loaders read what is in the file and fill in the
  structure. The leaves of `PlantTree` count in bytes of the file, 32 for a box.
- Free blocks of `Heap` and `MemoryPool` hold pointers, so blocks are aligned to them. The heaps are twice as large, Lua needs that.
- Structures of packets and saves have no pointers, their size is the same. When a decomp sync brings a new structure with one, compare the sizes of both builds (`-Xclang -fdump-record-layouts-complete`).
- ARM: a cast of a number that does not fit an integer gives another result there, so `Rounded` handles these itself. The options for SSE are only set on x86. Contraction (`fma`) stays off.
- The renderer writes to a part of a buffer that is not in use without waiting (`D3DLOCK_NOOVERWRITE`). Cards that draw in tiles were three times as slow without that.
- `BUILD_32` with `ORIGINAL_LAYOUT` still gives the objects the layout of the original.

## Byte order

Every machine so far is little-endian, but one like the Wii should stay possible. So new code reads files, packets and pixels byte by byte or with functions that have a place for swapping.
The port layer does so: pictures, sound data, films and network numbers. The game itself reads numbers and whole structures from its files into memory. A big-endian machine has to swap them here:

| Where | What |
|---|---|
| `Bfs.cpp`, `Bzf.cpp` | header, directory, hash table and entries of the archives; `DecryptBlock` works on numbers of 32 bits |
| `TrackLoader.cpp`, `ModelFile.cpp` | numbers one by one; vertices (floats and colors, by their format), indices of 16 bits, colors of the weather, matrices |
| `CarModel.cpp`, `ObjectParts.cpp`, `Ragdoll.cpp` | numbers, `PartPointData`, vertices of the parts, bones and their keys |
| `TrackCollision.cpp` | numbers, `TrackTriangle`, `TrackCollisionNode`, packed vertices |
| `SectorTree.cpp`, `ActiveNodes.cpp` | boxes, groups and `TreeNode`; the offsets, cells, rows and columns of `VisibilitySet` |
| `Scene.cpp` | plants and their colors |
| `Phrases.cpp`, `Font.cpp`, `LuaState.cpp` | offsets and texts of 16 bits, glyphs, compiled scripts |
| `Image.cpp`, `DeviceTexture.cpp` | TGA and DDS headers, pixels of 16 and 32 bits |
| `VideoPlayer.cpp`, `Sound.cpp` | chunks of AVI, 16-bit samples |
| `SaveGame.cpp`, `SaveDevice.cpp`, `Setup.cpp`, `Controller.cpp` | saves, `device.cfg`, key bindings. Swapped, they stay the same as on a PC |
| `NetworkMessage.h` and `Network.h` | packets: whole structures, also those of the original |

Also: `Color` is a number of 32 bits with bit fields, whose order depends on the compiler. `FloatBits` and `TreeNode` look at a float as a number, which works either way. `ActiveNodes.cpp` looks at
the bits of `m_changed` byte by byte. This list comes from reading the code, nothing has run on such a machine.

## Widescreen

The game keeps drawing for a screen of 4 to 3: `m_width` and `m_height` of the device are the size of this part, `g_sideWidth` is the room on each side in the same pixels, and
`g_widening` the whole width divided by `m_width`. `RenderDevice::SetViewport` and the projection of `Unk40` (drawing in pixels) are the two places that know the whole screen, and
`ViewVolume::Widen` makes a view of the scene wider. `GetScreenArea` includes the room at the sides, so that displays go to the edges. With 4 to 3 all of this does nothing.

## Pictures between the steps

`port/game/Smooth.cpp`. The original draws after each update, so at most 100 times a second. Here the picture shows the moment 10 ms ago: `AddFlaggedNode` reports what moves,
`SmoothStep` remembers its last two places, `BeginSmoothPicture` puts everything between them and `EndSmoothPicture` back to the same bits. Between both only drawing may happen.
`RaceLoop::DrawBetweenSteps` draws once more when no step is due. `FLATOUT_SMOOTH=0` turns it off, `FO_BETWEEN=2` draws two more pictures after each step of a replay.

**The picture is not free of effects on the simulation:** `ParticleRenderer::ChooseDetail` lets only those systems make particles that were seen, and these take numbers from the generator
of the computer drivers. So `CountVisible` asks the view of the original again: the exact place of the camera and 4 to 3. Whoever changes what is drawn, compares the recordings
with it: a `device.cfg` with a wide size in the folder `Savegame` of the recordings, and `FO_BETWEEN`.

## Options of the port

`port/src/Options.cpp` has the list, `port/include/options.h` the numbers and `GetPortOption`. The dialog shows what is in the list. A replay does not read the file, so that its pictures are always the same.
Nothing in the simulation may ask for an option.

## Draw distance

`g_drawDistance` is a factor for everything that depends on the distance while a race is drawn. `CameraView::m_farClipping` stays without it, as the particles read it and the random numbers of the
simulation depend on what they see. What is visible at all also comes from a list for each place of a track, made by the developers, which no factor changes.

## Pace and input lag

`port/src/Pace.cpp`. After a picture was shown, the race waits as long as the work of the last pictures allows, and reads the input only then. For this the card finishes each picture before
the window is touched. When the work does not fit into the time of a picture, it goes on at once as before and tries again after 120 pictures, and later each time. The driver may keep one picture at most.

`FLATOUT_STATS=1` writes a line for each second of a race: pictures, work, time waited, and how old the moment on the screen is. Another line for every 100 pictures says what they consisted of. `FLATOUT_LATE=0` turns the late reading off. With the path tracer `FLATOUT_STILL=64` puts the rays of 64 passes into each picture of a test (`GetFrontBufferData`), so it has little noise; in a pause it does that by itself.
A third line has the time of the graphics card in milliseconds, the middle one of 100 pictures. OpenGL says it for each part: shadow maps, depth, darker corners, maps such as the reflections, the scene, glow, the instruments
after it, and showing the picture. SDL has no clock of the card for Vulkan, so there it is only known for the whole picture and only in a replay. `tools/trace/looks.py` prints these lines for races on all kinds of track.
To measure without a window: `gamescope --backend headless -W 1920 -H 1080 -r 60 -- flatout-sdl ...` with `FO_KEYS` and `FO_DRIVE` (`port/game/Replay.cpp`).

## Windows

The build for Windows uses the same headers of `port/include`, not those of Windows. Functions that Windows has too get other names (`port/include/names.h`), because the libraries of the compiler
call the real ones. If the port gets a new function with a name of Windows, it has to be added there, else the linker reports it twice. Global objects are set up in the opposite order of the files
with MinGW, so `CMakeLists.txt` turns the list round, and the heap of the strings has a fixed first place. To run the recordings with Wine, give `tools/trace/test.sh` a script that calls `wine flatout.exe "$@"`.
