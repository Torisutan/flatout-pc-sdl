#ifndef PORT_INCLUDE_DAYLIGHT_H
#define PORT_INCLUDE_DAYLIGHT_H

#include <windows.h>
#include <d3d9.h>

// Another time of day (OPTION_DAYLIGHT). The files of each track have three suns and skies, but painted light only for the second one, and the game never chooses another. Here the light of the first or third one is made out of
// the painted one while the track is loaded: what the sun gave is taken away, the rest gets the colour of the new sky, and rays through the triangles of the track (LightProbes.cpp) tell where the new sun gets to.
class LuaValue;
class Texture;
class Scene;
class TrackObjects;
struct ModelBuffer;
int PortChooseDaylight(LuaValue &lightings, const char *stage, int weather);	// the number of the sun and sky to load, remembers both
void PortChangeDaylight(Scene *scene, TrackObjects *objects, const ModelBuffer *buffers, int numBuffers, int numLeafColors, int numTreePictures);
void PortChangePlant(DWORD &color);
void PortChangeLightMap(Texture *texture);	// each time its pixels were read
void PortGetPaintedSky(float *color);	// how white looks in the shade of the painted light, as a number. Only when the time is another
bool PortIsDusk();		// another sky, and not a clear one
int PortGetDaylight();	// 0: the painted light, else the number of the other sky and one more
// Shadows.cpp: for SUN_MAP_SIZE x SUN_MAP_SIZE places of a light map how much brighter than in the shade it is in the sun, less one, and the mean
void PortMeasureSun(IDirect3DTexture9 *texture, float (*result)[4], float *middle);

#endif
