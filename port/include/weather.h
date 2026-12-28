#ifndef PORT_INCLUDE_WEATHER_H
#define PORT_INCLUDE_WEATHER_H

#include <vector>

// Snow that falls on the winter tracks and rain on the others (OPTION_WEATHER), only seen, never felt. The air is a grid of cells that falls and drifts with the time of the race, and each cell has its flake
// or drops at places that come from the numbers of the cell. So nothing has to be kept, a replay has the same ones, and the ground finds the flakes above it for their shadows by the same numbers
// (GetSnowShade in surfaces.glsl). In the rain the ground is wet (RAIN there) and there is less of the sun
const float WEATHER_CELL = 1.0f;		// meters
const int WEATHER_REPEAT = 289;			// cells
const float WEATHER_SNOW = 1.0f, WEATHER_RAIN = 2.0f;

inline int PortMixCell(int x) { return (34 * x + 10) * x % WEATHER_REPEAT; }		// these two are in surfaces.glsl as well
inline int PortWrapCell(int x) { return (x + 1000 * WEATHER_REPEAT) % WEATHER_REPEAT; }

class Car;
class CameraView;
struct PathGlow;
void PortGetWeather(float *weather);					// for ShadowValues::m_snow: where the grid is now, then 0 or one of the two above
float PortGetSunInRain();								// how much of it gets through the clouds, 1 when it does not rain
bool PortIsWeatherLate();								// drawn when the pictures are mixed (temporal.h), or small flakes would leave dots behind. Not when it is drawn smaller, as the depth is gone then
void PortGetSnowWay(const float *before, const float *now, float *way);		// of all flakes, but for their swaying
void PortDrawWeather(const CameraView *view, int number, bool isMotion = false);	// after what is half transparent, or the snow into the map of temporal.h
void PortTakeFlakes(std::vector<PathGlow> &glows, const CameraView *view, int number);		// for path tracing (pathscene.h): the flakes or drops that this camera sees

// Splashes.cpp
void PortGetPuddles(float *puddles);					// for ShadowValues::m_puddles and PathSky: how far the pattern is moved in x and z, how much of it lies in a meter, how high the water stands (0: full, below: smaller)
void PortChoosePuddles();								// for a new race, not for its replay: other places and sizes, more or less water
void PortSplash(const Car *car);						// in each step: wheels in puddles throw water
void PortClearSplashes();								// for a new race
void PortAddSplashes();									// to the list of the game, before they are moved or drawn
void PortRemoveSplashes();								// and out of it again

#endif
