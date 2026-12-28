#ifndef PORT_INCLUDE_AIR_H
#define PORT_INCLUDE_AIR_H

// Sunbeams (OPTION_AIR): the air is a little hazy where the sun gets to it, and dark where a tree or a house is in the way. The way from the camera to each pixel is followed through the
// maps of the shadows of the track (shadows.h), in half of the width and height. Seen most towards the sun.
// The numbers for the shaders, in their order (air.glsl):
enum { NUM_AIR_MAPS = 3 };		// those of the track
struct AirValues
{
	float m_camera[4][4];					// from the view to the world
	float m_toMap[NUM_AIR_MAPS][4][4];		// from the world into a map
	float m_tiles[NUM_AIR_MAPS][4];			// set by the renderer: where the map is in the picture of all maps. OpenGL: the first one is its layer
	float m_volume[4];						// as in OcclusionValues
	float m_area[4];						// set by the renderer: left, top, width and height of the view in pixels of the depth
	float m_look[4];						// set by the renderer: pixels of the picture for one of the depth. Then 1 when the distances come from the map of the movement, which has leaves too, a number that changes with each picture, meters
	float m_sun[4];							// its colour, how strong the haze is
	float m_toSun[4];						// direction in the world
};

class CameraView;
class SceneRenderer;
void PortDrawAir(SceneRenderer *renderer, CameraView **views, int numViews);		// before smoke and dust

// Clouds.cpp
class SkyDome;
void PortSetCloudView(int view);			// for the sky that is drawn next, -1 as in the original
bool PortBeginClouds(const SkyDome &sky);	// true: the upper layer becomes all of the clouds
void PortEndClouds();

#endif
