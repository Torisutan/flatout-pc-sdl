// Falling snow (weather.h)
#include <math.h>
#include <string.h>
#include "Camera.h"
#include "DynamicObject.h"
#include "Material.h"
#include "Setup.h"
#include "Race.h"
#include "RenderDevice.h"
#include "Smooth.h"
#include "options.h"
#include "temporal.h"
#include "weather.h"

namespace
{

const float WIND_X = 0.9f, FALL = 1.3f, WIND_Z = 0.4f;		// meters a second
const float SMALLEST = 0.012f, LARGEST = 0.022f;			// half of the width of a flake, meters
const float NEAREST = 1.0f, SWAY = 0.15f;		// it is not in the way, so it has to be slow
const float LEAST_MOVING = 0.3f;	// thinner ones are more what is behind them
const float ROUND_CELL = SNOW_CELL * 0.87f + SWAY * 1.42f;	// from the middle of a cell to its farthest flake
const int CELLS = 12;		// to each side of the camera
const int CORNERS = 6, VERTICES_OF_FLAKE = CORNERS * 3, VERTICES_AT_ONCE = 50 * VERTICES_OF_FLAKE;		// see PIECES_AT_ONCE in Pieces.cpp
const float SMALL = 3.0f;		// pixels, up to that two triangles are enough: many vertices are slow with OpenGL, not to draw but to hand over

struct FlakeVertex
{
	Vector3 m_position;
	unsigned int m_color;
};

// These two are in surfaces.glsl as well
int Mix(int x) { return (34 * x + 10) * x % SNOW_REPEAT; }
int Wrap(int x) { return (x + 1000 * SNOW_REPEAT) % SNOW_REPEAT; }

bool Snows()
{
	if (GetPortOption(OPTION_WEATHER) <= 0.0f || !g_scene || !g_race)
		return false;
	const char *path = g_scene->m_path.c_str();		// "data/Tracks/Winter/..", but the game does not care for the case
	return strstr(path, "Winter") || strstr(path, "winter");
}

}

void PortGetSnow(float *snow)
{
	memset(snow, 0, 4 * sizeof(float));
	if (!Snows())
		return;
	const double around = SNOW_CELL * SNOW_REPEAT, time = g_race->GetTime() * 0.001 - GetSmoothDelay() + 100.0;
	snow[0] = (float)fmod(time * WIND_X, around);
	snow[1] = (float)(around - fmod(time * FALL, around));
	snow[2] = (float)fmod(time * WIND_Z, around);
	snow[3] = 1.0f;
}

bool PortIsSnowLate() { return PortHasMotion() && PortGetSceneSize() >= 1.0f; }

void PortGetSnowWay(const float *before, const float *now, float *way)
{
	const float around = SNOW_CELL * SNOW_REPEAT;
	for (int i = 0; i < 3; i++)
	{
		way[i] = now[i] - before[i];
		way[i] -= around * floorf(way[i] / around + 0.5f);
	}
}

void PortDrawSnow(const CameraView *view, bool isMotion)
{
	float snow[4];
	PortGetSnow(snow);
	if (snow[3] == 0.0f)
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
	const float wide = volume.m_right / volume.m_near, high = volume.m_top / volume.m_near, pixel = 2.0f * high / g_renderDevice->m_height, farthest = (CELLS - 1) * SNOW_CELL;
	const int first[3] = { (int)floorf((eye.x - snow[0]) / SNOW_CELL) - CELLS, (int)floorf((eye.y - snow[1]) / SNOW_CELL) - CELLS, (int)floorf((eye.z - snow[2]) / SNOW_CELL) - CELLS };
	FlakeVertex vertices[VERTICES_AT_ONCE];
	int count = 0;
	const int numCells = 2 * CELLS + 1, all = numCells * numCells * numCells;
	g_displayAdapter->BeginMaterial(&material);
	g_displayAdapter->BeginPass(0);
	for (int cell = 0; cell < all; cell++)
	{
		const int x = first[0] + cell % numCells, y = first[1] + cell / numCells % numCells, z = first[2] + cell / (numCells * numCells);
		// Most cells are out of sight as a whole, and this is done twice for each player
		const Vector3 middleOfCell(x * SNOW_CELL + snow[0] + SNOW_CELL * 0.5f - eye.x, y * SNOW_CELL + snow[1] + SNOW_CELL * 0.5f - eye.y, z * SNOW_CELL + snow[2] + SNOW_CELL * 0.5f - eye.z);
		const float cellAhead = middleOfCell.Dot(forward) + ROUND_CELL;
		const bool isSeen = cellAhead > NEAREST && middleOfCell.LengthSquared() < (farthest + ROUND_CELL) * (farthest + ROUND_CELL)
			&& fabsf(middleOfCell.Dot(right)) < cellAhead * wide + ROUND_CELL && fabsf(middleOfCell.Dot(up)) < cellAhead * high + ROUND_CELL;
		if (!isSeen && cell + 1 < all)
			continue;
		const int a = Mix(Mix(Mix(Wrap(x)) + Wrap(y)) + Wrap(z)), b = Mix(a + 17), c = Mix(b + 31);
		Vector3 place((x + (a + 0.5f) / SNOW_REPEAT) * SNOW_CELL + snow[0], (y + (b + 0.5f) / SNOW_REPEAT) * SNOW_CELL + snow[1], (z + (c + 0.5f) / SNOW_REPEAT) * SNOW_CELL + snow[2]);
		place.x += SWAY * sinf(place.y + a);
		place.z += SWAY * sinf(place.y * 0.8f + b);
		const Vector3 distance = place - eye;
		const float ahead = distance.Dot(forward), far = distance.Length();
		if (ahead > NEAREST && far < farthest && fabsf(distance.Dot(right)) < ahead * wide + 0.1f && fabsf(distance.Dot(up)) < ahead * high + 0.1f)
		{
			// Smaller than a pixel would flicker, so it gets thinner instead
			float size = SMALLEST + (LARGEST - SMALLEST) * c / SNOW_REPEAT, least = ahead * pixel * 1.2f, alpha = min(1.0f, 4.0f * (1.0f - far / farthest)) * min(1.0f, (ahead - NEAREST) * 2.0f);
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
