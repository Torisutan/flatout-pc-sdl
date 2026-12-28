// Puddles that the rain fills during a race, and the water that wheels throw out of them (weather.h). Only for the eye: the particles are in systems of their own that the game never counts, as it takes the
// detail of its own ones from those counts, and with it random numbers that the computer drivers use too
#include <math.h>
#include <string.h>
#include <time.h>
#include <map>
#include "Car.h"
#include "ParticleSystem.h"
#include "dirt.h"
#include "Race.h"
#include "RenderDevice.h"
#include "options.h"
#include "shadows.h"
#include "weather.h"

extern Vector2 g_waterFollowCar, g_waterSplashVelX, g_waterSplashVelY, g_waterSize, g_waterGrow, g_waterLife, g_waterAlpha;	// ParticleSystem.cpp
extern Vector3 g_waterColor;
extern float g_waterFadePeak;

namespace
{

const float START = 0.2f;				// how much higher the ground is that is still dry when the race starts
const float SLOWEST = 3.0f, FASTEST = 25.0f;		// meters a second: no water flies, and the most
const float GROUND_HEIGHT = 0.35f;		// how bright the ground is on average, the shaders take that of each place
const int LAST_ROAD = 8, FIRST_BESIDE = 13, LAST_GROUND = 19;		// see GROUNDS in Dirt.cpp, without ice
const int SNOW_BESIDE = 19;

typedef std::map<const Car *, WaterParticleSystem *> Systems;
Systems s_systems;
int s_numAdded;
unsigned int s_random = 88172645u;
float s_placeX, s_placeZ, s_scale = 1.0f, s_most, s_fillTime = 180.0f;		// the puddles of this race. most: how high the water stands in the end, fillTime: seconds until then

float Random()
{
	s_random ^= s_random << 13;
	s_random ^= s_random >> 17;
	s_random ^= s_random << 5;
	return (s_random >> 8) * (1.0f / 16777216.0f);
}
float RandomIn(const Vector2 &range) { return range.x + (range.y - range.x) * Random(); }

// The same as in path.glsl and in surfaces.glsl, which have different ones
float GetPart(int x, int z)
{
	if (g_direct3DDevice->HasOwnWorld())
		return ((((unsigned int)x * 1597334677u ^ (unsigned int)z * 3812015801u ^ 7u * 2912667907u) * 1597334677u) >> 16) / 65535.0f;
	return (PortMixCell(PortMixCell(PortMixCell(PortWrapCell(x)) + PortWrapCell(z)) + 7) + 0.5f) / WEATHER_REPEAT;
}
float GetSpots(float x, float z)
{
	const int cellX = (int)floorf(x), cellZ = (int)floorf(z);
	float partX = x - cellX, partZ = z - cellZ;
	partX *= partX * (3.0f - 2.0f * partX);
	partZ *= partZ * (3.0f - 2.0f * partZ);
	const float low = GetPart(cellX, cellZ) + (GetPart(cellX + 1, cellZ) - GetPart(cellX, cellZ)) * partX;
	const float high = GetPart(cellX, cellZ + 1) + (GetPart(cellX + 1, cellZ + 1) - GetPart(cellX, cellZ + 1)) * partX;
	return low + (high - low) * partZ;
}
// 0: none, 1: in it
float GetPuddle(const Vector3 &place, float up)
{
	float puddles[4];
	PortGetPuddles(puddles);
	const float x = place.x * puddles[2] + puddles[0], z = place.z * puddles[2] + puddles[1];		// a matrix of GLSL has its columns first
	const float height = GetSpots((0.8f * x - 0.6f * z) * 0.3f, (0.6f * x + 0.8f * z) * 0.3f) * 0.65f + GetSpots(0.6f * x + 0.8f * z + 40.0f, -0.8f * x + 0.6f * z + 40.0f) * 0.35f
		+ (GetSpots(x * 0.04f + 80.0f, z * 0.04f + 80.0f) - 0.5f) * 0.16f + (0.45f - GROUND_HEIGHT) * 0.2f + puddles[3];
	const float deep = min(max((height - 0.58f) / 0.06f, 0.0f), 1.0f), flat = min(max((up - 0.95f) / 0.04f, 0.0f), 1.0f);
	return deep * deep * (3.0f - 2.0f * deep) * flat;
}

void Add(WaterParticleSystem &system, const Vector3 &place, const Vector3 &velocity, float size, float grow, float life, float alpha, float weight, int column, int row, int cells)
{
	const ParticleRenderer &renderer = g_particleRenderer;
	SmokeParticle particle;
	memset(&particle, 0, sizeof(particle));
	particle.m_unkC = (row + cells) << 24 | (column + cells) << 16 | row << 8 | column;
	particle.m_time = renderer.m_unk20;
	particle.m_life = life;
	particle.m_size = size;
	particle.m_grow = grow * renderer.m_stepTime;
	particle.m_fadePeak = g_waterFadePeak;
	particle.m_weight = weight;
	const int opacity = (int)min((system.m_color >> 24) * alpha, 255.0f);
	particle.m_color.m_value = opacity << 24 | (system.m_color & 0xFFFFFF);
	particle.m_angle = Random() * 1023.0f;
	particle.m_angleSpeed = (1.0f - 2.0f * Random()) * renderer.m_stepTime;
	particle.m_position = place + velocity * renderer.m_unk20;
	particle.m_velocity = velocity * renderer.m_stepTime;
	memcpy(system.m_particles.Add(), &particle, sizeof(particle));
}

bool HasPuddles() { return PortGetSunInRain() < 1.0f && (PortHasDynamicShadows() || g_direct3DDevice->HasOwnWorld()); }

}

void PortGetPuddles(float *puddles)
{
	const float dry = g_race ? 1.0f - min(max(g_race->GetTime() * 0.001f / s_fillTime, 0.0f), 1.0f) : 1.0f;
	puddles[0] = s_placeX;
	puddles[1] = s_placeZ;
	puddles[2] = s_scale;
	puddles[3] = s_most - (START + s_most) * dry * dry;
}
void PortChoosePuddles()
{
	static unsigned int turn = (unsigned int)time(NULL);		// not GetRandomFloat, the simulation counts on its numbers
	s_random = (turn++ * 2654435761u) | 1u;
	for (int i = 0; i < 8; i++)		// the first ones are alike
		Random();
	s_placeX = Random() * WEATHER_REPEAT;
	s_placeZ = Random() * WEATHER_REPEAT;
	s_scale = 0.6f + 0.8f * Random();
	s_most = -0.06f + 0.1f * Random();
	s_fillTime = 120.0f + 180.0f * Random();
}

void PortClearSplashes()
{
	for (Systems::iterator next = s_systems.begin(); next != s_systems.end(); ++next)
		delete next->second;
	s_systems.clear();
}

void PortSplash(const Car *car)
{
	if (!HasPuddles())
		return;
	const Matrix &matrix = car->m_body.m_matrix;
	const Vector3 &speed = car->m_body.m_speed;
	const float strength = min((speed.Length() - SLOWEST) / (FASTEST - SLOWEST), 1.0f);
	WaterParticleSystem *&system = s_systems[car];
	if (!system)
	{
		system = new WaterParticleSystem;
	}
	system->m_position = *(const Vector3 *)matrix.m[3];
	if (strength <= 0.0f)
		return;
	for (int i = 0; i < 4; i++)
	{
		const CarWheel &wheel = car->m_wheels[i];
		const int surface = car->m_wheelSurfaces[i];
		if (!wheel.m_unk170 || surface < 1 || (surface > LAST_ROAD && surface < FIRST_BESIDE) || surface > LAST_GROUND || surface == SNOW_BESIDE)
			continue;
		const Vector3 local(wheel.m_matrix.m[3][0], wheel.m_matrix.m[3][1] - wheel.m_radius * 0.8f, wheel.m_matrix.m[3][2]);
		Vector3 place;
		TransformPoint(place, local, matrix);
		const float puddle = GetPuddle(place, car->m_groundNormals[i].y);
		if (puddle <= 0.1f)
			continue;
		PortWashCar(car, puddle);
		Vector4 color = g_scene->m_unkD60;		// that of all dust and smoke of the track: water of the road is clear, only from the ground beside it it takes some of that
		const float grey = color.x * 0.299f + color.y * 0.587f + color.z * 0.114f, share = surface <= 2 ? 0.0f : 0.6f;
		color.x = grey + (color.x - grey) * share;
		color.y = grey + (color.y - grey) * share;
		color.z = grey + (color.z - grey) * share;
		system->SetColor(color);
		const Vector3 &right = *(const Vector3 *)matrix.m[0];
		const float side = local.x < 0.0f ? -1.0f : 1.0f;
		if (Random() < puddle * strength * 0.5f)		// a sheet to the side, as in Unk4705c0
		{
			Vector3 velocity = right * (side * RandomIn(g_waterSplashVelX) * strength) + speed * RandomIn(g_waterFollowCar);
			velocity.y += RandomIn(g_waterSplashVelY) * strength;
			Add(*system, place + right * (side * 0.15f), velocity, RandomIn(g_waterSize) * 0.7f, RandomIn(g_waterGrow) * 0.7f, RandomIn(g_waterLife), RandomIn(g_waterAlpha) * (0.4f + 0.6f * puddle), 1.0f, (int)(Random() * 2.0f) * 4 + 8, 12, 4);
		}
		if (Random() < puddle * strength * 0.4f)		// and spray behind the wheel, as in AddSpray, but that has pictures of dust
		{
			Vector3 velocity = speed * 0.3f + right * ((Random() * 2.0f - 1.0f) * 2.0f * strength);
			velocity.y += 1.0f + 2.0f * strength * Random();
			Add(*system, place, velocity, 0.2f + 0.1f * Random(), 0.4f + 0.4f * strength, 0.6f + 0.3f * Random(), 0.25f, 0.4f, (int)(Random() * 2.0f) * 4 + 8, 12, 4);
		}
	}
}

// They are in the list only as long as they are moved or drawn
void PortAddSplashes()
{
	s_numAdded = 0;
	for (Systems::iterator next = s_systems.begin(); next != s_systems.end(); ++next)
	{
		if (!next->second->m_particles.m_count)
			continue;
		next->second->UpdateBounds();
		g_particleRenderer.m_unk4.Add(next->second);
		s_numAdded++;
	}
}
void PortRemoveSplashes()
{
	for (; s_numAdded > 0; s_numAdded--)
		g_particleRenderer.m_unk4.Erase(g_particleRenderer.m_unk4.End() - 1);
}
