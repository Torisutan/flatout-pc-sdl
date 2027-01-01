// Light from what shines in a race (lamps.h): the brake lamps, engines on fire and sparks. No car of the game has headlights, and its nitro has no flame.
// Only reads the simulation.
#include <algorithm>
#include <math.h>
#include <string.h>
#include "Camera.h"
#include "Car.h"
#include "CarLights.h"
#include "DeviceTexture.h"
#include "ParticleSystem.h"
#include "Player.h"
#include "Race.h"
#include "DebrisParticles.h"
#include "VectorTools.h"
#include "options.h"
#include "pathscene.h"
#include "pieces.h"
#include "shadows.h"
#include "tracklamps.h"
#include "weather.h"

namespace
{

const float BRAKE_COLOR[3] = { 1.1f, 0.05f, 0.02f }, FIRE_COLOR[3] = { 1.0f, 0.42f, 0.1f }, SPARK_COLOR[3] = { 1.0f, 0.6f, 0.25f };
const float BRAKE_REACH = 7.0f, FIRE_REACH = 9.0f, SPARK_REACH = 5.0f;		// meters
const float FIRE_STRENGTH = 1.1f, MOST_FIRE = 4.0f, SPARK_STRENGTH = 0.05f, MOST_SPARKS = 1.0f;
const float SPARK_GROUP = 1.5f;		// meters: sparks as close as that are one light
const int MAX_FOUND = 64;

struct FoundLamp : LampValues
{
	float m_size;			// half of its width in meters
	float m_distance;		// squared, from the camera
	bool operator<(const FoundLamp &other) const { return m_distance < other.m_distance; }
};
FoundLamp s_found[MAX_FOUND];
int s_numFound;

FoundLamp *AddLamp(const Vector3 &place, float reach, const float *color, float strength, float size)
{
	if (s_numFound == MAX_FOUND)
		return NULL;
	FoundLamp &lamp = s_found[s_numFound++];
	memcpy(lamp.m_place, &place, sizeof(place));
	lamp.m_place[3] = 1.0f / (reach * reach);
	lamp.m_size = size;
	for (int i = 0; i < 3; i++)
	{
		lamp.m_color[i] = color[i] * strength;
		lamp.m_direction[i] = 0.0f;
	}
	lamp.m_color[3] = lamp.m_direction[3] = 0.0f;
	return &lamp;
}

void FindBrakeLamps()
{
	for (int i = 0; i < g_lamps.GetCount(); i++)
	{
		const Lamp *source = g_lamps.Begin()[i];
		if (source->m_brightness <= 0.0f || !source->m_parent)
			continue;
		Matrix matrix;
		matrix.SetProduct(source->m_matrix, source->m_parent->m_worldMatrix);
		const Vector3 &direction = *(const Vector3 *)matrix.m[2];
		if (FoundLamp *lamp = AddLamp(*(const Vector3 *)matrix.m[3] + direction * 0.1f, BRAKE_REACH, BRAKE_COLOR, source->m_brightness, 0.08f))
		{
			memcpy(lamp->m_direction, &direction, sizeof(direction));
			lamp->m_direction[3] = 1.0f;
		}
	}
}

// All flames of a car are one light. How many there are changes all the time, so it flickers by itself
void FindFires()
{
	float time = g_particleRenderer.m_unk20;
	for (int i = 0; g_race && i < g_race->GetNumPlayers(); i++)
	{
		const Car *car = g_race->GetPlayer(i)->m_car;
		if (!car)
			continue;
		const ExhaustParticleSystem &system = car->m_exhaustSmoke;
		Vector3 sum(0.0f, 0.0f, 0.0f);
		float strength = 0.0f;
		for (int j = 0; j < (int)system.m_fires.m_count; j++)
		{
			const ExhaustParticle &flame = system.m_fires.m_particles[j];
			float age = flame.m_time - time, rest = (flame.m_life - age) / flame.m_life;
			if (rest <= 0.0f)
				continue;
			float weight = flame.m_color.m_alpha / 255.0f * rest * rest * flame.m_size;
			sum += (flame.m_velocity * age + flame.m_position) * weight;
			strength += weight;
		}
		if (strength <= 0.01f)
			continue;
		sum *= 1.0f / strength;
		Vector3 place;
		TransformPoint(place, sum, car->m_body.m_matrix);
		AddLamp(place + Vector3(0.0f, 0.3f, 0.0f), FIRE_REACH, FIRE_COLOR, std::min(strength * FIRE_STRENGTH, MOST_FIRE), 0.3f);
	}
}

void FindSparks()
{
	float stepTime = g_particleRenderer.m_stepTime, offset = stepTime - g_particleRenderer.m_unk20;
	int first = s_numFound;
	for (int i = 0; i < (int)g_sparks.m_count; i++)
	{
		const Spark &spark = g_sparks.m_particles[i];
		float age = (g_particleRenderer.m_numSteps - spark.m_step) * stepTime + spark.m_time + offset;
		if (age < 0.0f || age >= spark.m_life)
			continue;
		Vector3 place = spark.m_velocity * age + spark.m_position + Vector3(0.0f, g_sparkGravity, 0.0f) * 0.5f * (age * age);
		if (PortMovesParticles() && spark.m_step <= g_particleRenderer.m_numSteps)		// as DrawParticleStrips
			place = spark.m_physical.m_position + (spark.m_physical.m_before - spark.m_physical.m_position) * g_particleRenderer.m_unk24;
		float share = age / spark.m_life, strength = SPARK_STRENGTH * (1.0f - share * share);
		int j;
		for (j = first; j < s_numFound; j++)
		{
			if ((*(const Vector3 *)s_found[j].m_place - place).LengthSquared() < SPARK_GROUP * SPARK_GROUP)
				break;
		}
		if (j == s_numFound && !AddLamp(place, SPARK_REACH, SPARK_COLOR, 0.0f, 0.2f))
			return;
		s_found[j].m_color[3] = std::min(s_found[j].m_color[3] + strength, MOST_SPARKS);
	}
	for (int j = first; j < s_numFound; j++)
	{
		for (int i = 0; i < 3; i++)
			s_found[j].m_color[i] = SPARK_COLOR[i] * s_found[j].m_color[3];
	}
}

}

void PortFindLamps()
{
	s_numFound = 0;
	if (GetPortOption(OPTION_LAMPS) <= 0.0f)
		return;
	FindBrakeLamps();
	FindFires();
	FindSparks();
}

void PortTakeAllLamps(std::vector<PathLamp> &lamps)
{
	PortTakeAllTrackLamps(lamps);
	for (int i = 0; i < s_numFound; i++)
	{
		const FoundLamp &from = s_found[i];
		PathLamp lamp;
		memcpy(lamp.m_place, from.m_place, sizeof(lamp.m_place));
		memcpy(lamp.m_direction, from.m_direction, sizeof(lamp.m_direction));
		memcpy(lamp.m_color, from.m_color, sizeof(lamp.m_color));
		lamp.m_reach = 1.0f / sqrtf(from.m_place[3]);
		lamp.m_cone = from.m_direction[3];
		lamp.m_size = from.m_size;
		lamp.m_housing = 0.02f;
		lamps.push_back(lamp);
	}
}

// ParticleSystem.cpp: what the Draw functions of the particles read, and where they write to
extern float g_particleSizeScale, g_particleFarDistance, g_particleNearDistance;
extern unsigned int g_numParticleSprites;
extern Vector4 g_particleViewPlane;
extern Array<ParticleSprite> g_particleSprites;
extern Array<float> g_particleDistances;

namespace
{

const float FLAME_STRENGTH = 2.5f, PIECE_STRENGTH = 6.0f, SPARK_STREAK = 5.0f;

// color: as in Direct3D. place in the texture: as in ParticleSprite
PathGlow GetParticleGlow(const Vector3 &place, DWORD color, float light, int textureAt)
{
	PathGlow glow;
	memset(&glow, 0, sizeof(glow));
	memcpy(glow.m_place, &place, sizeof(glow.m_place));
	static Extended lights[256];
	static bool isReady;
	if (!isReady)
	{
		for (int j = 0; j < 256; j++)
			lights[j] = powf(j / 255.0f, 2.2f);
		isReady = true;
	}
	for (int i = 0; i < 3; i++)
		glow.m_color[i] = lights[color >> (16 - i * 8) & 255] * light;
	glow.m_uv[0] = g_particleTexturePlaces[textureAt & 31];
	glow.m_uv[1] = g_particleTexturePlaces[(textureAt >> 24) & 31];
	glow.m_uv[2] = g_particleTexturePlaces[(textureAt >> 16) & 31];
	glow.m_uv[3] = g_particleTexturePlaces[(textureAt >> 8) & 31];
	glow.m_least = glow.m_sharpness = 1.0f;
	glow.m_flags = PathGlow::PARTICLE;
	glow.m_texture = ((const DeviceTexture *)g_scene->m_unkE80.m_texture)->m_texture;
	return glow;
}
void AddFlame(std::vector<PathGlow> &glows, const Vector3 &place, float size, int angle, DWORD color, float light, int textureAt)
{
	if (light <= 0.0f || size <= 0.0f)
		return;
	const Vector2 &turn = g_particleTurns[angle & 1023];
	PathGlow glow = GetParticleGlow(place, color, light, textureAt);
	glow.m_right[0] = glow.m_up[1] = turn.x * size;
	glow.m_right[1] = turn.y * size;
	glow.m_up[0] = -turn.y * size;
	glow.m_flags |= PathGlow::TURNS;
	glows.push_back(glow);
}
// As Unk18 of the two systems that shine, but of all cars, as mirrors see those too that the camera does not
void TakeFlames(std::vector<PathGlow> &glows, Car *const *insideCars, int numViews)
{
	const float time = g_particleRenderer.m_unk20, step = g_particleRenderer.m_unk24;
	for (int i = 0; i < g_particleRenderer.m_unk4.GetCount(); i++)
	{
		const ParticleSystem *system = g_particleRenderer.m_unk4.Begin()[i];
		if (numViews == 1 && insideCars[0] && system->m_unk3C & 8 && system->m_car == insideCars[0])		// as FindVisible
			continue;
		if (system->m_type == 4)
		{
			const ParticlePool<ExhaustParticle> &flames = ((const ExhaustParticleSystem *)system)->m_fires;
			for (int j = 0; j < (int)flames.m_count; j++)
			{
				const ExhaustParticle &flame = flames.m_particles[j];
				const float age = flame.m_time - time, rest = (flame.m_life - age) / flame.m_life;
				Vector3 place = flame.m_velocity * age + flame.m_position;
				if (rest <= 0.0f)
					continue;
				if (system->m_car)
				{
					const Vector3 onCar = place;
					TransformPoint(place, onCar, system->m_car->m_body.m_matrix);
					if (PortMovesParticles())
						place += PortGetWind(system->m_car, age);
				}
				AddFlame(glows, place, (flame.m_grow * age + 1.0f) * flame.m_size, (int)(flame.m_angle - flame.m_angleSpeed * age), flame.m_color.m_value, flame.m_color.m_alpha / 255.0f * rest * rest * FLAME_STRENGTH, flame.m_unkC);
			}
		}
		else if (system->m_type == 1)		// splinters that glow
		{
			const ParticlePool<DebrisParticle> &pieces = ((const DebrisParticleSystem *)system)->m_unk64;
			for (int j = 0; j < (int)pieces.m_count; j++)
			{
				const DebrisParticle &piece = pieces.m_particles[j];
				const float age = piece.m_time - time, rest = (piece.m_life - age) / piece.m_life;
				Vector3 place = piece.m_position - piece.m_velocity * step;
				if (PortMovesParticles() && piece.m_physical.m_markTime == piece.m_time && piece.m_physical.m_markX == piece.m_position.x)		// PortPlace
					place = piece.m_physical.m_position + (piece.m_physical.m_before - piece.m_physical.m_position) * step;
				AddFlame(glows, place, (rest * rest * rest * 0.9f + 0.1f) * piece.m_size, (int)(piece.m_angle - piece.m_angleSpeed * age), piece.m_color.m_value, piece.m_color.m_alpha / 255.0f * rest * PIECE_STRENGTH, piece.m_unkC);
			}
		}
	}
}
// The game makes its list of smoke, dust, drops and splinters as for a camera that sees everything, and what it counts there is put back
void TakeSmoke(std::vector<PathGlow> &glows, Car *const *insideCars, int numViews)
{
	const int MOST_SPRITES = 4096;		// as DrawSprites
	int i, numSprites = 0;
	g_particleNearDistance = -1.0e9f;
	g_particleFarDistance = 1.0e9f;
	g_particleSizeScale = 1.0e12f;		// none is too small
	g_particleViewPlane = Vector4(0.0f, 0.0f, 0.0f, 0.0f);
	std::vector<ParticleSystem *> systems;
	PortAddSplashes();
	for (i = 0; i < g_particleRenderer.m_unk4.GetCount(); i++)
	{
		ParticleSystem *system = g_particleRenderer.m_unk4.Begin()[i];
		if (numViews == 1 && insideCars[0] && system->m_unk3C & 8 && system->m_car == insideCars[0])		// as FindVisible
			continue;
		if (system->m_numParticles <= 0 || numSprites + system->m_numParticles > MOST_SPRITES)
			continue;
		numSprites += system->m_numParticles;
		systems.push_back(system);
	}
	PortRemoveSplashes();
	if (numSprites == 0)
		return;
	g_particleDistances.Clear();
	g_particleSprites.Clear();
	g_particleSprites.Resize(numSprites);
	g_particleDistances.Resize(numSprites);
	g_numParticleSprites = 0;
	const bool wasPhysical = g_drawsPhysical;
	g_drawsPhysical = PortMovesParticles();
	for (i = 0; i < (int)systems.size(); i++)
	{
		const unsigned int numDrawn = systems[i]->m_numDrawn;
		systems[i]->Draw(63);
		systems[i]->m_numDrawn = numDrawn;
	}
	g_drawsPhysical = wasPhysical;
	for (i = 0; i < (int)g_numParticleSprites; i++)
	{
		const ParticleSprite &sprite = g_particleSprites[i];
		const size_t before = glows.size();
		AddFlame(glows, sprite.m_position, sprite.m_size, sprite.m_angle, sprite.m_color, 1.0f, sprite.m_unk10);
		if (glows.size() == before)
			continue;
		glows.back().m_least = (sprite.m_color >> 24) / 255.0f;
		glows.back().m_flags |= PathGlow::COVERS;
	}
}
// As DrawParticleStrips and DrawStripVertices. A streak is the way of the spark as the camera saw it that is closest to it, which moves too
void TakeSparks(std::vector<PathGlow> &glows, const CameraView *const *views, int numViews)
{
	const int MOST_STEPS = 6;
	const float stepTime = g_particleRenderer.m_stepTime, offset = stepTime - g_particleRenderer.m_unk20;
	const Vector3 gravity(0.0f, g_sparkGravity, 0.0f);
	for (int i = 0; i < (int)g_sparks.m_count; i++)
	{
		const Spark &spark = g_sparks.m_particles[i];
		const float age = (g_particleRenderer.m_numSteps - spark.m_step) * stepTime + spark.m_time + offset, share = age / spark.m_life;
		if (age < 0.0f || share >= 1.0f)
			continue;
		float lasted = age;
		Vector3 place = spark.m_velocity * age + spark.m_position + gravity * 0.5f * (age * age), velocity = gravity * age + spark.m_velocity;
		if (PortMovesParticles() && spark.m_step <= g_particleRenderer.m_numSteps)
		{
			const PhysicalPlace &physical = spark.m_physical;
			place = physical.m_position + (physical.m_before - physical.m_position) * g_particleRenderer.m_unk24;
			velocity = physical.m_velocity;
			lasted = std::min(lasted, physical.m_sinceHit);
		}
		const CameraView *view = views[0];
		for (int j = 1; j < numViews; j++)
		{
			if ((*(const Vector3 *)views[j]->m_matrix.m[3] - place).LengthSquared() < (*(const Vector3 *)view->m_matrix.m[3] - place).LengthSquared())
				view = views[j];
		}
		if ((*(const Vector3 *)view->m_matrix.m[3] - place).LengthSquared() >= 2500.0f)
			continue;
		const int steps = std::max(1, std::min(MOST_STEPS, (int)(lasted * 100.0f) + 1));
		const float before = steps * 0.01f;
		Vector3 seen, seenBefore, way;
		TransformPoint(seen, place, view->m_viewMatrices[0]);
		TransformPoint(seenBefore, place - velocity * before + gravity * 0.5f * (before * before), view->m_viewMatrices[steps]);
		Rotate(way, (seen - seenBefore) * 0.5f, view->m_matrix);
		PathGlow glow = GetParticleGlow(place - way, spark.m_color.m_value, spark.m_color.m_alpha / 255.0f * (1.0f - share * share) * SPARK_STREAK, spark.m_unkC);
		std::swap(glow.m_uv[0], glow.m_uv[2]);		// it begins where the spark is
		memcpy(glow.m_right, &way, sizeof(glow.m_right));
		glow.m_up[0] = spark.m_size;
		glow.m_flags |= PathGlow::STREAK;
		if (way.LengthSquared() > 1.0e-6f)
			glows.push_back(glow);
	}
}

}

// As DrawLamps in CarLights.cpp, without the camera
void PortTakeGlows(std::vector<PathGlow> &glows, const CameraView *const *views, Car *const *insideCars, int numViews)
{
	const float STRENGTH = 4.0f;
	PortTakeTrackGlows(glows);
	if (g_scene && g_scene->m_unkE80.m_texture)
	{
		TakeSmoke(glows, insideCars, numViews);
		TakeFlames(glows, insideCars, numViews);
		TakeSparks(glows, views, numViews);
	}
	for (int i = 0; i < g_lamps.GetCount(); i++)
	{
		const Lamp *lamp = g_lamps.Begin()[i];
		if (lamp->m_brightness <= 0.0f || !lamp->m_parent || !g_lampMaterial.m_texture)
			continue;
		Matrix matrix;
		matrix.SetProduct(lamp->m_matrix, lamp->m_parent->m_worldMatrix);
		PathGlow glow;
		for (int j = 0; j < 3; j++)
		{
			glow.m_place[j] = matrix.m[3][j];
			glow.m_right[j] = matrix.m[0][j] * lamp->m_size.x * 0.5f;
			glow.m_up[j] = matrix.m[1][j] * lamp->m_size.y * 0.5f;
			glow.m_direction[j] = matrix.m[2][j];
			glow.m_color[j] = lamp->m_maxAlpha * lamp->m_brightness * STRENGTH;
		}
		glow.m_uv[0] = lamp->m_mapping.z;
		glow.m_uv[1] = lamp->m_mapping.w;
		glow.m_uv[2] = lamp->m_mapping.x;
		glow.m_uv[3] = lamp->m_mapping.y;
		glow.m_least = lamp->m_maxAlpha > 0.0f ? lamp->m_minAlpha / lamp->m_maxAlpha : 0.0f;
		glow.m_sharpness = lamp->m_sharpness;
		glow.m_flags = 0;
		glow.m_texture = ((const DeviceTexture *)g_lampMaterial.m_texture)->m_texture;
		glows.push_back(glow);
	}
	for (int view = 0; view < numViews; view++)
		PortTakeFlakes(glows, views[view], view);		// the last ones, as there can be too many
}

int PortTakeLamps(const CameraView *view, LampValues *lamps)
{
	const Vector3 &eye = *(const Vector3 *)view->m_worldMatrix.m[3];
	for (int i = 0; i < s_numFound; i++)
		s_found[i].m_distance = (*(const Vector3 *)s_found[i].m_place - eye).LengthSquared();
	std::sort(s_found, s_found + s_numFound);
	const int numTrackLamps = PortTakeTrackLamps(eye, lamps), count = std::min(s_numFound, (int)MAX_LAMPS - numTrackLamps);
	for (int i = 0; i < count; i++)
		lamps[numTrackLamps + i] = s_found[i];
	return numTrackLamps + count;
}
