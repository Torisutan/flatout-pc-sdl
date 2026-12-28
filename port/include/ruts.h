#ifndef PORT_INCLUDE_RUTS_H
#define PORT_INCLUDE_RUTS_H

// What the wheels press into loose ground during a race (OPTION_RELIEF 3), only seen, never felt. Ruts.cpp keeps the ground where cars drove as tiles from above, in the fixed steps of the race, so a replay has
// the same ones. For each view the card has a map of what is around the camera: a tile always has the same place in it, and as the map repeats, the coordinates are those of the world (GetRut in surfaces.glsl)
enum
{
	RUT_TILE = 128,			// points along a side of a tile
	RUT_LEVELS = 5,			// each one half as wide as the one before
	RUT_MAP_TILES = 32,
	RUT_MAP = RUT_TILE * RUT_MAP_TILES,
	RUT_GROUND = 180,		// a byte where nothing drove. 0 is the deepest, above it is what was pushed aside
	MAX_RUT_MAPS = 4
};
const float RUT_TILE_SIZE = 8.0f;		// meters
struct RutTile
{
	int m_x, m_y;							// in the map, in tiles
	const unsigned char *m_levels[RUT_LEVELS];
};

class Car;
class CameraView;
struct Vector3;
void PortClearRuts();
void PortPressGround(const Car *car, int wheel, const Vector3 *place, float width);		// in each step. Without a place the wheel is in the air or on hard ground
void PortSendRuts(CameraView **views, int numViews);										// once for a picture

#endif
