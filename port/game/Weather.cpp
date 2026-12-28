// Falling snow and rain (weather.h)
#include <math.h>
#include <string.h>
#include "Camera.h"
#include "Car.h"
#include "DynamicObject.h"
#include "Material.h"
#include "Player.h"
#include "Setup.h"
#include "Race.h"
#include "RenderDevice.h"
#include "Smooth.h"
#include "options.h"
#include "pathscene.h"
#include "temporal.h"
#include "weather.h"

namespace
{

const float WIND_X = 0.9f, SNOW_FALL = 1.3f, RAIN_FALL = 9.0f, WIND_Z = 0.4f;		// meters a second
const float SMALLEST = 0.012f, LARGEST = 0.022f;			// half of the width of a flake, meters
const float NEAREST = 1.0f, SWAY = 0.15f;		// it is not in the way, so it has to be slow
const float LEAST_MOVING = 0.3f;	// thinner ones are more what is behind them
const float ROUND_CELL = WEATHER_CELL * 0.87f + SWAY * 1.42f;	// from the middle of a cell to its farthest flake
const float DROP = 0.0015f, DROP_TIME = 0.02f, LONGEST = 0.7f, DROP_ALPHA = 0.45f;		// half of its width in meters, how long the eye sees one, meters
const int DROPS = 3;		// of a cell
const float SUN_IN_RAIN = 0.45f;		// in surfaces.glsl as well
const int CELLS = 12;		// to each side of the camera
const int CORNERS = 6, VERTICES_OF_FLAKE = CORNERS * 3, VERTICES_AT_ONCE = 50 * VERTICES_OF_FLAKE;		// see PIECES_AT_ONCE in Pieces.cpp
const float SMALL = 3.0f;		// pixels, up to that two triangles are enough: many vertices are slow with OpenGL, not to draw but to hand over

struct FlakeVertex
{
	Vector3 m_position;
	unsigned int m_color;
};

// These two are in surfaces.glsl as well
int Mix(int x) { return (34 * x + 10) * x % WEATHER_REPEAT; }
int Wrap(int x) { return (x + 1000 * WEATHER_REPEAT) % WEATHER_REPEAT; }

float GetKind()
{
	const float wanted = GetPortOption(OPTION_WEATHER);
	if (wanted <= 0.0f || !g_scene || !g_race)
		return 0.0f;
	const char *path = g_scene->m_path.c_str();		// "data/Tracks/Winter/..", but the game does not care for the case
	if (strstr(path, "Winter") || strstr(path, "winter"))
		return WEATHER_SNOW;
	return wanted > 1.0f ? WEATHER_RAIN : 0.0f;
}

// Drops are lines, as long as they fly while the eye looks, seen from the car
Vector3 GetStreak(int number)
{
	Vector3 streak(WIND_X, -RAIN_FALL, WIND_Z);
	const Player *player = g_race->m_viewports[number].m_player;
	if (player && player->m_car)
		streak -= player->m_car->m_body.m_speed;
	return streak * min(DROP_TIME, LONGEST / streak.Length());
}

void AddCorner(FlakeVertex *&vertex, const Vector3 &position, unsigned int color)
{
	vertex->m_position = position;
	vertex->m_color = color;
	vertex++;
}

}

void PortGetWeather(float *weather)
{
	memset(weather, 0, 4 * sizeof(float));
	const float kind = GetKind();
	if (kind == 0.0f)
		return;
	const double around = WEATHER_CELL * WEATHER_REPEAT, time = g_race->GetTime() * 0.001 - GetSmoothDelay() + 100.0;
	weather[0] = (float)fmod(time * WIND_X, around);
	weather[1] = (float)(around - fmod(time * (kind == WEATHER_RAIN ? RAIN_FALL : SNOW_FALL), around));
	weather[2] = (float)fmod(time * WIND_Z, around);
	weather[3] = kind;
}

float PortGetSunInRain() { return GetKind() == WEATHER_RAIN ? SUN_IN_RAIN : 1.0f; }

bool PortIsWeatherLate() { return PortHasMotion() && PortGetSceneSize() >= 1.0f; }

void PortGetSnowWay(const float *before, const float *now, float *way)
{
	const float around = WEATHER_CELL * WEATHER_REPEAT;
	for (int i = 0; i < 3; i++)
	{
		way[i] = now[i] - before[i];
		way[i] -= around * floorf(way[i] / around + 0.5f);
	}
}

void PortDrawWeather(const CameraView *view, int number, bool isMotion)
{
	float snow[4];
	PortGetWeather(snow);
	const bool rains = snow[3] == WEATHER_RAIN;
	if (snow[3] == 0.0f || (rains && isMotion) || (g_direct3DDevice && g_direct3DDevice->HasOwnWorld()))
		return;
	static Material material;
	static DrawCall call;
	material.m_texture = NULL;
	material.m_flags = isMotion ? 1 : 3;
	material.m_unk14 = 1;
	material.m_unk18 = 0;
	material.m_shader = g_renderDevice->GetShader(16);
	call.m_material = &material;
	call.m_format = D3DFVF_XYZ | D3DFVF_DIFFUSE;
	call.m_vertexSize = sizeof(FlakeVertex);
	call.m_primitiveType = D3DPT_TRIANGLELIST;
	call.m_vertexBuffer = g_displayAdapter->GetDynamicVertexBuffer(call.m_format, call.m_vertexSize);
	call.m_indexBuffer = NULL;
	const Matrix &matrix = view->m_worldMatrix;
	const Vector3 &right = *(const Vector3 *)matrix.m[0], &up = *(const Vector3 *)matrix.m[1], &forward = *(const Vector3 *)matrix.m[2], &eye = *(const Vector3 *)matrix.m[3];
	Vector3 corners[CORNERS + 1];
	int i;
	for (i = 0; i <= CORNERS; i++)
		corners[i] = right * cosf(i * (2.0f * PI / CORNERS)) + up * sinf(i * (2.0f * PI / CORNERS));
	const ViewVolume &volume = view->m_volume;
	const float wide = volume.m_right / volume.m_near, high = volume.m_top / volume.m_near, pixel = 2.0f * high / g_renderDevice->m_height, farthest = (CELLS - 1) * WEATHER_CELL;
	const int first[3] = { (int)floorf((eye.x - snow[0]) / WEATHER_CELL) - CELLS, (int)floorf((eye.y - snow[1]) / WEATHER_CELL) - CELLS, (int)floorf((eye.z - snow[2]) / WEATHER_CELL) - CELLS };
	const Vector3 streak = GetStreak(number);
	const float round = ROUND_CELL + (rains ? LONGEST * 0.5f : 0.0f);
	FlakeVertex vertices[VERTICES_AT_ONCE];
	int count = 0;
	const int numCells = 2 * CELLS + 1, all = numCells * numCells * numCells;
	g_displayAdapter->BeginMaterial(&material);
	g_displayAdapter->BeginPass(0);
	for (int cell = 0; cell < all; cell++)
	{
		const int x = first[0] + cell % numCells, y = first[1] + cell / numCells % numCells, z = first[2] + cell / (numCells * numCells);
		// Most cells are out of sight as a whole, and this is done twice for each player
		const Vector3 middleOfCell(x * WEATHER_CELL + snow[0] + WEATHER_CELL * 0.5f - eye.x, y * WEATHER_CELL + snow[1] + WEATHER_CELL * 0.5f - eye.y, z * WEATHER_CELL + snow[2] + WEATHER_CELL * 0.5f - eye.z);
		const float cellAhead = middleOfCell.Dot(forward) + round;
		const bool isSeen = cellAhead > NEAREST && middleOfCell.LengthSquared() < (farthest + round) * (farthest + round)
			&& fabsf(middleOfCell.Dot(right)) < cellAhead * wide + round && fabsf(middleOfCell.Dot(up)) < cellAhead * high + round;
		if (!isSeen && cell + 1 < all)
			continue;
		const int a = Mix(Mix(Mix(Wrap(x)) + Wrap(y)) + Wrap(z)), b = Mix(a + 17), c = Mix(b + 31);
		Vector3 place((x + (a + 0.5f) / WEATHER_REPEAT) * WEATHER_CELL + snow[0], (y + (b + 0.5f) / WEATHER_REPEAT) * WEATHER_CELL + snow[1], (z + (c + 0.5f) / WEATHER_REPEAT) * WEATHER_CELL + snow[2]);
		if (rains)
		{
			for (int drop = 0, hash = c; drop < DROPS; drop++)
			{
				const Vector3 distance = place - eye;
				const float ahead = distance.Dot(forward), far = distance.Length(), least = ahead * pixel * 0.6f;
				if (ahead > NEAREST && far < farthest)
				{
					const float size = max(DROP, least);
					const unsigned int middle = (unsigned int)(255.0f * DROP_ALPHA * DROP / size * min(1.0f, 2.0f * (1.0f - far / farthest)) * min(1.0f, (ahead - NEAREST) * 2.0f) + 0.5f) << 24 | 0xC8D2DC;
					Vector3 side(streak.y * distance.z - streak.z * distance.y, streak.z * distance.x - streak.x * distance.z, streak.x * distance.y - streak.y * distance.x);
					side *= size / max(side.Length(), 1.0e-6f);
					const Vector3 half = streak * 0.5f;
					FlakeVertex *vertex = &vertices[count];
					AddCorner(vertex, place - half - side, middle);
					AddCorner(vertex, place - half + side, middle);
					AddCorner(vertex, place + half + side, middle);
					AddCorner(vertex, place - half - side, middle);
					AddCorner(vertex, place + half + side, middle);
					AddCorner(vertex, place + half - side, middle);
					count += 6;
				}
				hash = Mix(hash + 5);
				place.x = (x + (hash + 0.5f) / WEATHER_REPEAT) * WEATHER_CELL + snow[0];
				hash = Mix(hash + 11);
				place.y = (y + (hash + 0.5f) / WEATHER_REPEAT) * WEATHER_CELL + snow[1];
				hash = Mix(hash + 23);
				place.z = (z + (hash + 0.5f) / WEATHER_REPEAT) * WEATHER_CELL + snow[2];
			}
		}
		place.x += SWAY * sinf(place.y + a);
		place.z += SWAY * sinf(place.y * 0.8f + b);
		const Vector3 distance = place - eye;
		const float ahead = distance.Dot(forward), far = distance.Length();
		if (!rains && ahead > NEAREST && far < farthest && fabsf(distance.Dot(right)) < ahead * wide + 0.1f && fabsf(distance.Dot(up)) < ahead * high + 0.1f)
		{
			// Smaller than a pixel would flicker, so it gets thinner instead
			float size = SMALLEST + (LARGEST - SMALLEST) * c / WEATHER_REPEAT, least = ahead * pixel * 1.2f, alpha = min(1.0f, 4.0f * (1.0f - far / farthest)) * min(1.0f, (ahead - NEAREST) * 2.0f);
			if (size < least)
			{
				alpha *= size * size / (least * least);
				size = least;
			}
			if (!isMotion || alpha >= LEAST_MOVING)
			{
				const bool isSmall = size < ahead * pixel * SMALL;
				const unsigned int color = 0xECF0F6, middle = (unsigned int)(alpha * (isSmall ? 200.0f : 255.0f)) << 24 | color;
				FlakeVertex *vertex = &vertices[count];
				count += isSmall ? 6 : VERTICES_OF_FLAKE;
				if (isSmall)
				{
					static const float sides[6][2] = { { -1.0f, 0.0f }, { 0.0f, 1.0f }, { 1.0f, 0.0f }, { -1.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, -1.0f } };
					for (i = 0; i < 6; i++)
					{
						vertex[i].m_position = place + right * (sides[i][0] * size) + up * (sides[i][1] * size);
						vertex[i].m_color = middle;
					}
				}
				for (i = 0; !isSmall && i < CORNERS; i++, vertex += 3)
				{
					vertex[0].m_position = place;
					vertex[0].m_color = middle;
					vertex[1].m_position = place + corners[i] * (size * 1.5f);
					vertex[2].m_position = place + corners[i + 1] * (size * 1.5f);
					vertex[1].m_color = vertex[2].m_color = color;
				}
			}
		}
		if (!count || (count <= VERTICES_AT_ONCE - VERTICES_OF_FLAKE && cell + 1 < all))
			continue;
		void *target = call.m_vertexBuffer->Lock(count * sizeof(FlakeVertex));
		if (target)
		{
			memcpy(target, vertices, count * sizeof(FlakeVertex));
			call.m_numVertices = count;
			call.m_numPrimitives = count / 3;
			call.m_numIndices = 0;
			call.m_firstVertex = call.m_vertexBuffer->m_firstVertex;
			call.m_unk20 = 0;
			call.m_vertexBuffer->Unlock();
			g_displayAdapter->Draw(&call, 0);
		}
		count = 0;
	}
	g_displayAdapter->EndMaterial();
}

// The flakes of PortDrawWeather as particles, so that each one gets the light of the place where it is
void PortTakeFlakes(std::vector<PathGlow> &glows, const CameraView *view, int number)
{
	const float WHITE = 0.85f, CLEAR = 0.7f, SOFT = 1.5f;		// how much light snow and a drop give back, and how much wider the soft edge makes a flake
	float snow[4];
	PortGetWeather(snow);
	if (snow[3] == 0.0f)
		return;
	const bool rains = snow[3] == WEATHER_RAIN;
	const Matrix &matrix = view->m_worldMatrix;
	const Vector3 &right = *(const Vector3 *)matrix.m[0], &up = *(const Vector3 *)matrix.m[1], &forward = *(const Vector3 *)matrix.m[2], &eye = *(const Vector3 *)matrix.m[3];
	const ViewVolume &volume = view->m_volume;
	const float wide = volume.m_right / volume.m_near, high = volume.m_top / volume.m_near, pixel = 2.0f * high / g_renderDevice->m_height, farthest = (CELLS - 1) * WEATHER_CELL;
	const int first[3] = { (int)floorf((eye.x - snow[0]) / WEATHER_CELL) - CELLS, (int)floorf((eye.y - snow[1]) / WEATHER_CELL) - CELLS, (int)floorf((eye.z - snow[2]) / WEATHER_CELL) - CELLS };
	const int numCells = 2 * CELLS + 1, all = numCells * numCells * numCells;
	PathGlow glow;
	memset(&glow, 0, sizeof(glow));
	glow.m_color[0] = glow.m_color[1] = glow.m_color[2] = rains ? CLEAR : WHITE;
	glow.m_sharpness = 1.0f;
	glow.m_flags = (rains ? PathGlow::STREAK : PathGlow::TURNS) | PathGlow::PARTICLE | PathGlow::COVERS | PathGlow::ROUND;
	if (rains)
	{
		const Vector3 half = GetStreak(number) * 0.5f;
		memcpy(glow.m_right, &half, sizeof(glow.m_right));
		glow.m_up[0] = DROP * SOFT;		// the shader makes it as wide as a pixel, and thinner for that
	}
	const float round = ROUND_CELL + (rains ? LONGEST * 0.5f : 0.0f);
	for (int cell = 0; cell < all; cell++)
	{
		const int x = first[0] + cell % numCells, y = first[1] + cell / numCells % numCells, z = first[2] + cell / (numCells * numCells);
		const Vector3 middle(x * WEATHER_CELL + snow[0] + WEATHER_CELL * 0.5f - eye.x, y * WEATHER_CELL + snow[1] + WEATHER_CELL * 0.5f - eye.y, z * WEATHER_CELL + snow[2] + WEATHER_CELL * 0.5f - eye.z);
		const float cellAhead = middle.Dot(forward) + round;
		if (cellAhead <= NEAREST || middle.LengthSquared() >= (farthest + round) * (farthest + round) || fabsf(middle.Dot(right)) >= cellAhead * wide + round || fabsf(middle.Dot(up)) >= cellAhead * high + round)
			continue;
		const int a = Mix(Mix(Mix(Wrap(x)) + Wrap(y)) + Wrap(z)), b = Mix(a + 17), c = Mix(b + 31);
		Vector3 place((x + (a + 0.5f) / WEATHER_REPEAT) * WEATHER_CELL + snow[0], (y + (b + 0.5f) / WEATHER_REPEAT) * WEATHER_CELL + snow[1], (z + (c + 0.5f) / WEATHER_REPEAT) * WEATHER_CELL + snow[2]);
		for (int drop = 0, hash = c; rains && drop < DROPS; drop++)
		{
			const Vector3 distance = place - eye;
			const float ahead = distance.Dot(forward), far = distance.Length();
			if (ahead > NEAREST && far < farthest)
			{
				glow.m_least = DROP_ALPHA * min(1.0f, 2.0f * (1.0f - far / farthest)) * min(1.0f, (ahead - NEAREST) * 2.0f);
				memcpy(glow.m_place, &place, sizeof(glow.m_place));
				glows.push_back(glow);
			}
			hash = Mix(hash + 5);
			place.x = (x + (hash + 0.5f) / WEATHER_REPEAT) * WEATHER_CELL + snow[0];
			hash = Mix(hash + 11);
			place.y = (y + (hash + 0.5f) / WEATHER_REPEAT) * WEATHER_CELL + snow[1];
			hash = Mix(hash + 23);
			place.z = (z + (hash + 0.5f) / WEATHER_REPEAT) * WEATHER_CELL + snow[2];
		}
		if (rains)
			continue;
		place.x += SWAY * sinf(place.y + a);
		place.z += SWAY * sinf(place.y * 0.8f + b);
		const Vector3 distance = place - eye;
		const float ahead = distance.Dot(forward), far = distance.Length();
		if (ahead <= NEAREST || far >= farthest || fabsf(distance.Dot(right)) >= ahead * wide + 0.1f || fabsf(distance.Dot(up)) >= ahead * high + 0.1f)
			continue;
		float size = SMALLEST + (LARGEST - SMALLEST) * c / WEATHER_REPEAT;
		const float least = ahead * pixel * 1.2f;
		glow.m_least = min(1.0f, 4.0f * (1.0f - far / farthest)) * min(1.0f, (ahead - NEAREST) * 2.0f);
		if (size < least)		// thinner instead, as smaller than a pixel would flicker
		{
			glow.m_least *= size * size / (least * least);
			size = least;
		}
		memcpy(glow.m_place, &place, sizeof(glow.m_place));
		glow.m_right[0] = glow.m_up[1] = size * SOFT;
		glows.push_back(glow);
	}
}
