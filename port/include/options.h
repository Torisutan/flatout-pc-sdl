#ifndef PORT_INCLUDE_OPTIONS_H
#define PORT_INCLUDE_OPTIONS_H

// Options.cpp: what only the port has. An option has the value of the original in a replay, unless the environment has another one
enum
{
	OPTION_DISTANCE,	// factor
	OPTION_SHADOWS,		// size of the pictures of the shadows, 0 without shadows
	OPTION_SMOOTH,		// pictures between the steps of the simulation
	OPTION_LIMIT,		// pictures per second, 0 as many as the screen shows, -1 without limit
	OPTION_VSYNC,
	OPTION_RENDERER,	// 1 is Vulkan, 2 the path tracer (PathRenderer.cpp), all others OpenGL. 3.3 does not use what OpenGL 4.6 has, 0 and 4.6 do when it is there
	OPTION_SCALE,		// 2: the picture is drawn with twice the width and height and scaled down, 1 as in the original, less: the race is drawn smaller and made larger over time (temporal.h). 0: a size that is fast enough for 60 pictures a second (DrawnSize.h), for OpenGL and Vulkan only with OPTION_CALM, else the same as 1: GetDrawnSize
	OPTION_UPSCALER,	// what makes the race of the path tracer larger: 3: FSR 3.1 (Upscaler.cpp), 4: FSR 4 where it runs (Fsr4.h), only for Windows
	OPTION_PIECES,		// the first on the page "Effects" of the settings, those before are on "Picture" (Dialog.cpp). Most new pieces at once (pieces.h). 0: none, and the particles of the game move as in the original
	OPTION_DYNAMIC,		// 1: shadows of everything on everything (shadows.h), 0: a picture for each car as in the original
	OPTION_REFLECTIONS,	// 2: as 1, and ice, metal floors and water show what is on the screen (surfaces.glsl), needs OPTION_CALM. 1: cars reflect what is around them (reflections.h), 0: a picture of a landscape as in the original
	OPTION_OCCLUSION,	// 1: corners and places where things touch are darker (occlusion.h)
	OPTION_EDGES,		// 1: smoke and dust get thinner where they touch something (occlusion.h)
	OPTION_GLOW,		// 1: light brighter than white glows (glow.h), read when the window opens
	OPTION_RELIEF,		// 1: ground and walls are as rough as their textures look, 2: what is near the camera is as deep as its texture looks, by g_reliefs (GetBumps in surfaces.glsl), 3: and keeps the ruts of the wheels (ruts.h), read when the window opens, needs OPTION_DYNAMIC
	OPTION_MATERIALS,	// 1: the sun shines on surfaces as on what they are made of (materials.h), read when the window opens, needs OPTION_DYNAMIC
	OPTION_LIGHT,		// 1: light is added up as light, may be brighter than white and comes into the picture as on film (surfaces.glsl, glow.glsl), 2: and what moves gets that of the place where it is (probes.h), read when the window opens
	OPTION_LAMPS,		// 1: brake lamps, fire and sparks light what is near them (shadows.h), needs OPTION_DYNAMIC
	OPTION_CALM,		// 1: pictures are mixed over time, so that edges and fine patterns do not flicker (temporal.h), read when the window opens
	OPTION_AIR,			// 1: sunbeams (air.h), 2: also clouds with depth. Needs OPTION_DYNAMIC
	OPTION_WEATHER,		// 1: snow falls on the winter tracks (weather.h), 2: also rain on all others, for the wet ground read when the window opens, which needs OPTION_DYNAMIC
	OPTION_DIRT,		// 1: mud and snow stick to the cars (dirt.h), read when the window opens, needs OPTION_DYNAMIC
	OPTION_DAYLIGHT,	// 1 and 2: the first and the third of the three times of day of a track, for which the game has no painted light (daylight.h), 3: another one for each race; needs OPTION_DYNAMIC
	NUM_PORT_OPTIONS
};
float GetPortOption(int option);
float PortGetAutomaticSize();	// Resources.cpp
inline float GetDrawnSize()
{
	const float size = GetPortOption(OPTION_SCALE);
	return size > 0.0f ? size : PortGetAutomaticSize();
}
enum { COMPUTER_WEAK, COMPUTER_MIDDLE, COMPUTER_STRONG };
int PortGetStrength();			// Cards.cpp. Weak: small ARM boards such as the Raspberry Pi, and where the processor draws. Middle: graphics that are built into the processor, and without Vulkan. Strong: a graphics card, and macOS
bool PortCanFollowRays();		// Vulkan.cpp. Whether there is a graphics card for the path tracer, takes a moment
bool PortHasFsr4();				// Fsr4.cpp. Whether its library lies beside the program
bool PortIsWeakComputer();
bool PortWantsBestPicture();	// whether the first start chooses the size of the screen and antialiasing. Not in a replay and not on a weak computer
bool PortGetDesktopSize(int *width, int *height);
// Launch.cpp: what the command line chooses for one start
int PortShowsSettings();		// the window with the settings before the game, 0 or 1
void PortShowNotice(unsigned int time);		// waits as long as the notice at the start is shown, but not after a key or a button
bool PortHidesSettings();		// a launcher shows them, so the first start needs no window for them
bool PortGetWantedSize(int *width, int *height);
int PortGetWantedSamples(int chosen, unsigned int types);	// the most that the bits in types allow

// The menu goes in steps of 10 ms and shows a picture after each. For a faster screen it also shows some without a step in between.
bool PortHasFastMenu();			// whether the screen is that fast or the player limits the pictures, then PortIsMenuPictureDue says when the next one is begun
bool PortIsMenuPictureDue();

#endif
