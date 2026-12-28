#ifndef PORT_INCLUDE_WEATHER_H
#define PORT_INCLUDE_WEATHER_H

// Snow that falls on the winter tracks (OPTION_WEATHER), only seen, never felt. The air is a grid of cells that falls and drifts with the time of the race, and each cell has one flake at a place that
// comes from the numbers of the cell. So nothing has to be kept, a replay has the same flakes, and the ground finds those above it for their shadows by the same numbers (GetSnowShade in surfaces.glsl)
const float SNOW_CELL = 1.0f;		// meters
const int SNOW_REPEAT = 289;		// cells

class CameraView;
void PortGetSnow(float *snow);						// for ShadowValues::m_snow: where the grid is now, then 1, or 0 without snow
bool PortIsSnowLate();								// drawn when the pictures are mixed (temporal.h), or small flakes would leave dots behind. Not when it is drawn smaller, as the depth is gone then
void PortGetSnowWay(const float *before, const float *now, float *way);		// of all flakes, but for their swaying
void PortDrawSnow(const CameraView *view, bool isMotion = false);		// after what is half transparent, or into the map of temporal.h

#endif
