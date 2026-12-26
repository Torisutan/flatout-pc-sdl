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
	OPTION_RENDERER,	// 1 is Vulkan, all others OpenGL. 3.3 does not use what OpenGL 4.6 has, 0 and 4.6 do when it is there
	NUM_PORT_OPTIONS
};
float GetPortOption(int option);

#endif
