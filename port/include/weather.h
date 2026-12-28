#ifndef PORT_INCLUDE_WEATHER_H
#define PORT_INCLUDE_WEATHER_H

#include <vector>

// Snow that falls on the winter tracks and rain on the others (OPTION_WEATHER), only seen, never felt. The air is a grid of cells that falls and drifts with the time of the race, and each cell has its flake
// or drops at places that come from the numbers of the cell. So nothing has to be kept, a replay has the same ones, and the ground finds the flakes above it for their shadows by the same numbers
// (GetSnowShade in surfaces.glsl). In the rain the ground is wet (RAIN there) and there is less of the sun
const float WEATHER_CELL = 1.0f;		// meters
const int WEATHER_REPEAT = 289;			// cells
const float WEATHER_SNOW = 1.0f, WEATHER_RAIN = 2.0f;

class CameraView;
struct PathGlow;
void PortGetWeather(float *weather);					// for ShadowValues::m_snow: where the grid is now, then 0 or one of the two above
float PortGetSunInRain();								// how much of it gets through the clouds, 1 when it does not rain
bool PortIsWeatherLate();								// drawn when the pictures are mixed (temporal.h), or small flakes would leave dots behind. Not when it is drawn smaller, as the depth is gone then
void PortGetSnowWay(const float *before, const float *now, float *way);		// of all flakes, but for their swaying
void PortDrawWeather(const CameraView *view, int number, bool isMotion = false);	// after what is half transparent, or the snow into the map of temporal.h
void PortTakeFlakes(std::vector<PathGlow> &glows, const CameraView *view, int number);		// for path tracing (pathscene.h): the flakes or drops that this camera sees

#endif
