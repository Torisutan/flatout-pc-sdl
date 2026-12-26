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
	NUM_PORT_OPTIONS
};
float GetPortOption(int option);

#endif
