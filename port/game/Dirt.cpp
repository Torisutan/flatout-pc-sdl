#include "dirt.h"
#include <math.h>
#include <string.h>
#include <map>
#include "Car.h"
#include "DynamicObject.h"
#include "Material.h"
#include "Player.h"
#include "Race.h"
#include "options.h"
#include "shadows.h"
#include "weather.h"

extern IDirect3DDevice9 *g_direct3DDevice;

namespace
{

struct Dirt
{
	Dirt() : m_isKnown(false), m_mud(0.0f), m_snow(0.0f), m_sand(0.0f) {}
	bool m_isKnown;
	float m_x, m_z;
	float m_mud, m_snow, m_sand;
};
enum Kind { HARD, MUD, SAND, SNOW };
struct Ground
{
	Kind m_kind;
	float m_much;
};
// In the order of data/global/dynamics/surfaces.bed. The game does not keep the names, and the sounds do not tell them apart: all dirt roads sound like gravel, trees like mud
const Ground GROUNDS[] =
{
	{ HARD, 0.0f },						// no collision
	{ HARD, 0.0f }, { HARD, 0.0f },		// roads, each also with marks: tarmac
	{ SAND, 0.3f }, { SAND, 0.3f },		// hard
	{ MUD, 1.0f }, { MUD, 1.0f },		// medium
	{ SAND, 0.8f }, { SAND, 0.8f },		// soft
	{ HARD, 0.0f }, { HARD, 0.0f },		// ice
	{ SNOW, 1.0f }, { SNOW, 1.0f },		// snow
	{ SAND, 0.8f }, { MUD, 0.4f }, { MUD, 0.7f }, { SAND, 0.9f }, { HARD, 0.0f }, { MUD, 1.0f }, { SNOW, 1.0f }		// beside them: bank of sand, grass, forest, sand, rock, mould, snow. The rest are things
};
const float MUD_WAY = 700.0f, SNOW_WAY = 400.0f, SNOW_FALLS = 1200.0f, MUD_FALLS = 6000.0f, MUD_WASHED = 1500.0f, LONGEST = 3.0f;		// meters

std::map<const Car *, Dirt> s_dirt;
std::map<const Material *, const Car *> s_cars;
bool s_isUsed = false, s_isSet = false;

bool HasDirt() { return GetPortOption(OPTION_DIRT) > 0.0f && (PortHasDynamicShadows() || g_direct3DDevice->HasOwnWorld()); }

void Clear()
{
	static const float nothing[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	if (s_isSet)
		g_direct3DDevice->SetPixelShaderConstantF(DIRT_CONSTANT + 2, nothing, 1);
	s_isSet = false;
}

float GetDistance(const Vector3 &a, const Vector3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

}

void PortCleanCars()
{
	s_dirt.clear();
	s_cars.clear();
}

void PortDirtyCar(const Car *car)
{
	if (!HasDirt())
		return;
	Dirt &dirt = s_dirt[car];
	const float *place = car->m_rootNode->m_matrix.m[3];
	const float x = place[0] - dirt.m_x, z = place[2] - dirt.m_z, way = dirt.m_isKnown ? sqrtf(x * x + z * z) : 0.0f;
	dirt.m_isKnown = true;
	dirt.m_x = place[0];
	dirt.m_z = place[2];
	if (way <= 0.0f || way > LONGEST)		// put somewhere else
		return;
	for (int i = 0; i < 4; i++)
	{
		const unsigned int surface = car->m_wheelSurfaces[i];
		if (!car->m_wheels[i].m_unk170 || surface >= sizeof(GROUNDS) / sizeof(GROUNDS[0]))		// in the air, on a thing
			continue;
		const Ground &ground = GROUNDS[surface];
		const float part = way * 0.25f, more = part * ground.m_much;
		if (ground.m_kind == SNOW)
			dirt.m_snow += (1.0f - dirt.m_snow) * more / SNOW_WAY;
		else
			dirt.m_snow -= dirt.m_snow * part / SNOW_FALLS;
		if (ground.m_kind == MUD || ground.m_kind == SAND)
		{
			dirt.m_mud += (1.0f - dirt.m_mud) * more / MUD_WAY;
			dirt.m_sand += ((ground.m_kind == SAND ? 1.0f : 0.0f) - dirt.m_sand) * more / MUD_WAY * 2.0f;
		}
		else
			dirt.m_mud -= dirt.m_mud * part / MUD_FALLS;
		if (PortGetSunInRain() < 1.0f)
			dirt.m_mud -= dirt.m_mud * part / MUD_WASHED;
	}
}

void PortFindDirtyCars()
{
	s_cars.clear();
	if (!HasDirt() || !g_race)
		return;
	for (int i = 0; i < g_race->GetNumPlayers(); i++)
	{
		const Car *car = g_race->GetPlayer(i)->m_car;
		if (!car || !s_dirt.count(car))
			continue;
		for (unsigned int j = 0; j < (unsigned int)car->m_materials.GetCount(); j++)
			s_cars[car->m_materials.m_begin[j]] = car;
	}
}

void PortUseDirt(bool on)
{
	Clear();
	s_isUsed = on && !s_cars.empty();
}

bool PortGetDirt(const Material *material, DirtValues &values)
{
	std::map<const Material *, const Car *>::const_iterator found = s_cars.find(material);
	if (found == s_cars.end())
		return false;
	const Car *car = found->second;
	const Dirt &dirt = s_dirt[car];
	const Matrix &place = car->m_rootNode->m_worldMatrix;
	const Vector3 &right = *(const Vector3 *)place.m[0], &up = *(const Vector3 *)place.m[1], &forward = *(const Vector3 *)place.m[2], &origin = *(const Vector3 *)place.m[3];
	const CenterBox &box = car->m_startBox;
	const DirtValues now =
	{
		{ up.x, up.y, up.z, (GetDistance(up, origin) + box.m_center.y - box.m_halfSize.y) * DIRT_SCALE },
		{ forward.x, forward.y, forward.z, (GetDistance(forward, origin) + box.m_center.z) * DIRT_SCALE },
		{ dirt.m_mud, dirt.m_snow, dirt.m_sand, (GetDistance(right, origin) + box.m_center.x) * DIRT_SCALE }
	};
	memcpy(values, now, sizeof(values));
	return dirt.m_mud + dirt.m_snow > 0.0f;
}

void PortSetDirt(const Material *material)
{
	if (!s_isUsed)
		return;
	DirtValues values;
	if (!PortGetDirt(material, values))
	{
		Clear();
		return;
	}
	g_direct3DDevice->SetPixelShaderConstantF(DIRT_CONSTANT, values[0], 3);
	s_isSet = true;
}
