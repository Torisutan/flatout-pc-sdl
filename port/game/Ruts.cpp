#include "ruts.h"
#include <math.h>
#include <string.h>
#include <map>
#include <utility>
#include <vector>
#include "Camera.h"
#include "d3d9.h"
#include "options.h"
#include "shadows.h"
#include "VectorMath.h"

extern IDirect3DDevice9 *g_direct3DDevice;

namespace
{

const float POINT = RUT_TILE_SIZE / RUT_TILE, PRESSED = 0.28f /* of what is left, by each wheel */, EDGE = 0.33f, SHORTEST = 0.12f, LONGEST = 3.0f;
const unsigned int MOST_TILES = 4000;		// 87 MB, a long track has about 1500

struct Tile
{
	Tile() : m_change(0) { memset(m_points, RUT_GROUND, sizeof(m_points)); }
	unsigned int m_change;		// the number of the last one
	unsigned char m_points[RUT_TILE * RUT_TILE * 4 / 3 + 1];
};
typedef std::pair<int, int> Place;
typedef std::map<Place, Tile *> Tiles;
struct Wheel
{
	Wheel() : m_isDown(false) {}
	bool m_isDown;
	float m_x, m_z;
};
struct Slot
{
	Slot() : m_change(0) {}
	Place m_place;
	unsigned int m_change;		// of the tile when it was sent, 0 for ground without ruts
};

Tiles s_tiles;
std::map<std::pair<const Car *, int>, Wheel> s_wheels;
Slot s_slots[MAX_RUT_MAPS][RUT_MAP_TILES][RUT_MAP_TILES];
unsigned int s_lastChange = 0;

Tile *FindTile(const Place &place)
{
	Tiles::iterator found = s_tiles.find(place);
	return found != s_tiles.end() ? found->second : NULL;
}

// Where the ground goes to. off: from the middle of the wheel, 1 is its edge
float GetShape(float off)
{
	if (off < 0.8f)
		return -1.0f;
	if (off < 1.4f)
		return -1.0f + (off - 0.8f) / 0.6f * (1.0f + EDGE);
	return EDGE * (1.0f - (off - 1.4f) / 0.8f);
}

void Press(float fromX, float fromZ, float toX, float toZ, float width)
{
	const float half = width * 0.5f, reach = half * 2.2f, wayX = toX - fromX, wayZ = toZ - fromZ, square = wayX * wayX + wayZ * wayZ, length = sqrtf(square);
	const int left = (int)floorf((min(fromX, toX) - reach) / POINT), right = (int)floorf((max(fromX, toX) + reach) / POINT);
	const int top = (int)floorf((min(fromZ, toZ) - reach) / POINT), bottom = (int)floorf((max(fromZ, toZ) + reach) / POINT);
	Tile *tile = NULL;
	Place last;
	for (int z = top; z <= bottom; z++)
	{
		for (int x = left; x <= right; x++)
		{
			const float px = (x + 0.5f) * POINT - fromX, pz = (z + 0.5f) * POINT - fromZ, along = px * wayX + pz * wayZ;
			if (along < 0.0f || along >= square)		// each point once, or the ends of the pieces would be deeper
				continue;
			const float off = fabsf(px * wayZ - pz * wayX) / length / half;
			if (off >= 2.2f)
				continue;
			const Place place((x & ~(RUT_TILE - 1)) / RUT_TILE, (z & ~(RUT_TILE - 1)) / RUT_TILE);
			if (!tile || place != last)
			{
				last = place;
				tile = FindTile(place);
				if (!tile)
				{
					if (s_tiles.size() >= MOST_TILES)
						return;
					tile = s_tiles[place] = new Tile;
				}
				tile->m_change = ++s_lastChange;
			}
			unsigned char &point = tile->m_points[(z & (RUT_TILE - 1)) * RUT_TILE + (x & (RUT_TILE - 1))];
			const float shape = GetShape(off), now = (point - RUT_GROUND) / (float)RUT_GROUND;
			if (shape > 0.0f && now < -0.15f)
				continue;		// what is pushed aside does not fill the rut beside it
			point = (unsigned char)max(0.0f, min(255.0f, (now + (shape - now) * PRESSED) * RUT_GROUND + RUT_GROUND + 0.5f));
		}
	}
}

void MakeLevels(Tile &tile)
{
	const unsigned char *from = tile.m_points;
	for (int size = RUT_TILE / 2, level = 1; level < RUT_LEVELS; size /= 2, level++)
	{
		unsigned char *to = const_cast<unsigned char *>(from) + size * size * 4;
		for (int y = 0; y < size; y++)
		{
			const unsigned char *row = from + y * 2 * size * 2;
			for (int x = 0; x < size; x++)
				to[y * size + x] = (unsigned char)((row[x * 2] + row[x * 2 + 1] + row[x * 2 + size * 2] + row[x * 2 + size * 2 + 1] + 2) / 4);
		}
		from = to;
	}
}

bool HasRuts() { return GetPortOption(OPTION_RELIEF) > 2.0f && PortHasDynamicShadows(); }

}

void PortClearRuts()
{
	for (Tiles::iterator next = s_tiles.begin(); next != s_tiles.end(); ++next)
		delete next->second;
	s_tiles.clear();
	s_wheels.clear();
}

void PortPressGround(const Car *car, int wheel, const Vector3 *place, float width)
{
	if (!HasRuts())
		return;
	Wheel &before = s_wheels[std::make_pair(car, wheel)];
	if (!place)
	{
		before.m_isDown = false;
		return;
	}
	if (before.m_isDown)
	{
		const float x = place->x - before.m_x, z = place->z - before.m_z, square = x * x + z * z;
		if (square < SHORTEST * SHORTEST)
			return;
		if (square < LONGEST * LONGEST)		// else it was put somewhere else
			Press(before.m_x, before.m_z, place->x, place->z, width);
	}
	before.m_isDown = true;
	before.m_x = place->x;
	before.m_z = place->z;
}

void PortSendRuts(CameraView **views, int numViews)
{
	if (!HasRuts())
		return;
	static unsigned char s_nothing[RUT_TILE * RUT_TILE];
	memset(s_nothing, RUT_GROUND, sizeof(s_nothing));
	for (int i = 0; i < numViews && i < MAX_RUT_MAPS; i++)
	{
		if (!g_direct3DDevice->HasRuts(i))		// a new map has nothing in it
		{
			for (int y = 0; y < RUT_MAP_TILES; y++)
				for (int x = 0; x < RUT_MAP_TILES; x++)
					s_slots[i][y][x] = Slot();
		}
		const Matrix &camera = views[i]->m_worldMatrix;
		const int left = (int)floorf(camera.m[3][0] / RUT_TILE_SIZE + 0.5f) - RUT_MAP_TILES / 2, top = (int)floorf(camera.m[3][2] / RUT_TILE_SIZE + 0.5f) - RUT_MAP_TILES / 2;
		std::vector<RutTile> changed;
		for (int y = top; y < top + RUT_MAP_TILES; y++)
		{
			for (int x = left; x < left + RUT_MAP_TILES; x++)
			{
				const Place place(x, y);
				Tile *tile = FindTile(place);
				RutTile sent;
				sent.m_x = x & (RUT_MAP_TILES - 1);
				sent.m_y = y & (RUT_MAP_TILES - 1);
				Slot &slot = s_slots[i][sent.m_y][sent.m_x];
				const unsigned int change = tile ? tile->m_change : 0;
				if (slot.m_change == change && (!change || slot.m_place == place))
					continue;
				slot.m_place = place;
				slot.m_change = change;
				if (tile)
					MakeLevels(*tile);
				const unsigned char *points = tile ? tile->m_points : s_nothing;
				for (int level = 0, size = RUT_TILE; level < RUT_LEVELS; level++, size /= 2)
				{
					sent.m_levels[level] = points;
					if (tile)
						points += size * size;
				}
				changed.push_back(sent);
			}
		}
		g_direct3DDevice->SetRuts(i, changed.empty() ? NULL : &changed[0], (int)changed.size());
	}
}
