#ifndef PORT_INCLUDE_SHADOWS_H
#define PORT_INCLUDE_SHADOWS_H

// Shadows of everything on everything (OPTION_DYNAMIC). port/game/Shadows.cpp draws the scene as the sun sees it, the renderer puts the depth of that into
// NUM_SHADOW_MAPS maps and changes the shaders of what is drawn while D3DRS_PORT_SHADOWS is not 0.
enum
{
	NUM_STATIC_MAPS = 3,		// of the track, each one larger and coarser than the one before
	NUM_MOVING_MAPS = 2,		// of cars and loose things
	UNDER_MAP = NUM_STATIC_MAPS + NUM_MOVING_MAPS,	// cars and loose things from below: the ground close under them gets less light from the sky, also in the shade
	NUM_SHADOW_MAPS,
	SUN_MAP_SIZE = 64			// how strong the sun is at each place of the light map: as ShadowValues::m_sun, four numbers for a point
};
enum ShadowReceiver
{
	SHADOWS_NONE,
	SHADOWS_GROUND,				// texture 0 is the light map: its alpha says how much of the sun got there, that goes and the new one comes
	SHADOWS_LIT,				// lit when it is drawn, with the light of the sun in the pixel constant 2: 0.2 of it are always there, as in the original
	SHADOWS_PAINTED,			// the light is in the colours: only what moves takes something of it away, and only where the sun gets to
	SHADOWS_WATER,				// lakes and brooks. Everything else in their layer stays as it is
	SHADOWS_GLASS,				// the windows of the cars in the rain
	SHADOWS_CLOUDS,				// not a receiver: the light of the sun in the clouds (Clouds.cpp)
	SHADOWS_EDGES,				// nothing of shadows: smoke and dust that get thinner close to what is behind them (occlusion.h)
	SHADOWS_SOFT,				// not a receiver: in a map, what is half transparent takes half of the points, spread out
	SHADOWS_SHINES,				// not a receiver: flames, sparks and lamps are brighter than white, so they glow (glow.h)
	SHADOWS_SHINES_EDGES		// that and SHADOWS_EDGES
};
inline bool HasSoftEdges(int receiver) { return receiver == SHADOWS_EDGES || receiver == SHADOWS_SHINES_EDGES; }
const float SHINING = 1.3f;		// in the numbers of the picture

#include <vector>
struct PathLamp;		// pathscene.h
struct PathGlow;
// A light that is not the sun (OPTION_LAMPS): only near, throws no shadows
struct LampValues
{
	float m_place[4];		// in the world, then 1 / the square of how far it reaches
	float m_color[4];		// as light, one meter away
	float m_direction[4];	// where it shines to, the last one is 1, or 0 to all sides
};
enum { MAX_LAMPS = 24 };

// In the order and with the gaps that the shaders read them (std140)
struct ShadowValues
{
	float m_camera[4][4];						// from the view to the world
	float m_toLight[NUM_SHADOW_MAPS][4][4];		// from the world into a map
	float m_volume[4];							// half of the width and the height that the view sees at a distance of 1, then the viewport in pixels: 1 / width and 1 / height
	float m_viewport[4];						// its corner in pixels, then the distance from which the shadows go over into the painted ones, and 1 / the length of that
	float m_sun[4];								// the last one is the first map of this view. The others: how much brighter it is in the sun than in the shade, where there is no map of that: 0 the same, 1 twice as bright
	float m_light[4];							// the pixel constant 2 for something wholly in the sun, and see m_screen
	float m_under[4];							// UNDER_MAP: from one point that is read to the next, how high things have an effect (both in units of the map), how much light they take. Then the number of lamps
	float m_screen[4];							// for what is mirrored from the screen (temporal.h): 1 when it can be, else 0, a number that changes with each picture, the distance of the sky. The last one and that of m_light are for the depth of water, which is m_screen[3] / (depth - m_light[3]), or 0
	float m_motionArea[4];						// set by the renderer: left, top, width and height of the view in pixels of the map of the movement
	float m_beforeArea[4];						// the same in the last picture, as parts of it
	float m_snow[4];							// PortGetWeather in weather.h
	float m_puddles[4];							// PortGetPuddles
	LampValues m_lamps[MAX_LAMPS];
};

class CameraView;
class Car;
class SceneRenderer;
bool PortHasDynamicShadows();
extern float g_shadowMapDepth;		// how far the near plane of a map is behind the camera, otherwise 0: small things are left out by their distance from that plane
extern bool g_drawsShadowMap;		// trees are then either near or far: half transparent, as between both, they would throw no shadow at all
void PortDrawShadowMaps(SceneRenderer *renderer, CameraView **views, int numViews);	// between SaveRenderTarget and RestoreRenderTarget
void PortFindLamps();											// Lamps.cpp, once for a picture
void PortTakeAllLamps(std::vector<PathLamp> &lamps);				// with the size of each one, for the path tracer
void PortTakeGlows(std::vector<PathGlow> &glows, const CameraView *const *views, Car *const *insideCars, int numViews);	// what lamps, flames, sparks, smoke, dust and drops themselves look like
int PortTakeLamps(const CameraView *view, LampValues *lamps);	// the nearest ones, how many
const ShadowValues *PortGetShadowValues(int view);			// of this picture, NULL without
void PortSetShadows(ShadowReceiver receiver, int view = 0);					// for what is drawn next

#endif
