// Turns the painted light of a track into that of another time of day, see daylight.h
#include "daylight.h"
#include <math.h>
#include <string.h>
#include <time.h>
#include <algorithm>
#include <vector>
#include "Color.h"
#include "DeviceBuffers.h"
#include "DeviceTexture.h"
#include "Image.h"
#include "LineBatch.h"
#include "LuaTable.h"
#include "Material.h"
#include "Model.h"
#include "RenderDevice.h"
#include "TrackNodes.h"
#include "TrackObject.h"
#include "Tree.h"
#include "normals.h"
#include "options.h"
#include "probes.h"
#include "shadows.h"

namespace
{

const int EDGE = 1024;		// of the picture that says where the sun gets to, over the light map
const int RAYS = 4;			// for each vertex: leaves let some through

struct Daylight
{
	float m_direction[3];	// to the sun
	float m_sun[3], m_sky[3];	// as light
};
Daylight s_old, s_new;
bool s_isChanged = false;
bool s_isDusk = false;
int s_number = 0;		// PortGetDaylight
std::vector<float> s_seen;	// EDGE x EDGE: how much of the new sun gets to the ground

float ToLight(float number) { return powf(std::max(number, 0.0f), 2.2f); }
float ToNumber(float light) { return powf(std::max(light, 0.0f), 1.0f / 2.2f); }
float Limit(float value, float low, float high) { return std::max(low, std::min(high, value)); }

Daylight Read(LuaValue lighting)
{
	Daylight read;
	Vector3 place = lighting.GetVector3("SunPosition"), sun = lighting.GetVector3("SunColor"), bright = lighting.GetVector3("AmbientColor"), dark = lighting.GetVector3("AmbientBlack");
	const float length = sqrtf(place.x * place.x + place.y * place.y + place.z * place.z), strength = lighting.GetFloat("SunIntensity");
	const float *places = &place.x, *suns = &sun.x, *brights = &bright.x, *darks = &dark.x;
	for (int i = 0; i < 3; i++)
	{
		read.m_direction[i] = places[i] / length;
		read.m_sun[i] = ToLight(suns[i] / 255.0f * strength);
		read.m_sky[i] = ToLight((brights[i] + darks[i]) / 510.0f);
	}
	return read;
}

bool HasSky(LuaValue &lightings, int number, int weather)
{
	return number != weather && !lightings[number + 1].IsNil() && !lightings[number + 1]["Atmosphere"].IsNil() && !lightings[number + 1]["HorizonTexture"].IsNil();
}
bool IsSame(LuaValue one, LuaValue other)
{
	const Vector3 light = one.GetVector3("AmbientColor"), otherLight = other.GetVector3("AmbientColor");
	return !strcmp(one.GetString("Atmosphere"), other.GetString("Atmosphere")) && light.x == otherLight.x && light.y == otherLight.y && light.z == otherLight.z;
}

// How much brighter or darker in the numbers of a picture something gets that had and has so much of the sun
float GetChange(int color, float oldSun, float newSun)
{
	return ToNumber((s_new.m_sky[color] + s_new.m_sun[color] * newSun) / (s_old.m_sky[color] + s_old.m_sun[color] * oldSun));
}
DWORD ChangeColor(DWORD color, float oldSun, float newSun)
{
	DWORD changed = color & 0xFF000000;
	for (int i = 0; i < 3; i++)
	{
		const int shift = 16 - 8 * i;
		changed |= (DWORD)Limit((color >> shift & 255) * GetChange(i, oldSun, newSun) + 0.5f, 0.0f, 255.0f) << shift;
	}
	return changed;
}

bool IsGround(const Material *material) { return material->m_texture && strstr(material->m_texture->m_name.c_str(), "lightmap"); }

// The places of the light map and of the vertices with light in their colours
struct Collector : TrackVisitor
{
	std::vector<float> m_map;			// for each point of the picture a place, and whether there is one
	std::vector<bool> m_isUsed;
	std::vector<float> m_places;		// of the vertices, RAYS times each
	std::vector<unsigned char *> m_colors;
	std::vector<float> m_facing[2];		// how much the old and the new sun shine on it
	std::vector<bool> m_isSeen;			// by the number of the vertex in all buffers
	bool m_hasNormals;

	void Visit(const DrawCall &call, const char *vertices, int size, int first, const int *indices)
	{
		const DWORD format = call.m_format;
		const int colorAt = 12 + (format & D3DFVF_NORMAL ? 12 : 0), textureAt = colorAt + (format & D3DFVF_DIFFUSE ? 4 : 0) + (format & D3DFVF_SPECULAR ? 4 : 0);
		if (IsGround(call.m_material))
		{
			float at[3][3], uv[3][2];
			for (int i = 0; i < 3; i++)
			{
				memcpy(at[i], vertices + indices[i] * size, sizeof(at[i]));
				memcpy(uv[i], vertices + indices[i] * size + textureAt, sizeof(uv[i]));
			}
			Fill(at, uv);
			return;
		}
		if (!(format & D3DFVF_DIFFUSE))
			return;
		for (int i = 0; i < 3; i++)
		{
			const int number = first + indices[i];
			if (number >= (int)m_isSeen.size())
				m_isSeen.resize(number + 10000);
			if (m_isSeen[number])
				continue;
			m_isSeen[number] = true;
			const char *vertex = vertices + indices[i] * size;
			float place[3], normal[3] = { 0.0f, 0.0f, 0.0f };
			memcpy(place, vertex, sizeof(place));
			if (m_hasNormals)
				memcpy(normal, vertex + size - sizeof(normal), sizeof(normal));
			const bool isFlat = normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2] > 0.5f;
			for (int j = 0; j < 2; j++)
			{
				const float *to = j ? s_new.m_direction : s_old.m_direction;
				m_facing[j].push_back(isFlat ? std::max(0.0f, normal[0] * to[0] + normal[1] * to[1] + normal[2] * to[2]) : 0.4f);
			}
			m_colors.push_back((unsigned char *)vertex + colorAt);
			for (int j = 0; j < RAYS; j++)
			{
				for (int k = 0; k < 3; k++)
					m_places.push_back(place[k] + normal[k] * 0.05f);
			}
		}
	}
	void Fill(const float at[3][3], const float uv[3][2])
	{
		float x[3], y[3];
		int i;
		for (i = 0; i < 3; i++)
		{
			x[i] = uv[i][0] * EDGE - 0.5f;
			y[i] = uv[i][1] * EDGE - 0.5f;
		}
		const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
		if (fabsf(area) < 1.0e-6f)
			return;
		const int left = std::max(0, (int)ceilf(std::min(x[0], std::min(x[1], x[2])) - 0.5f)), right = std::min(EDGE - 1, (int)floorf(std::max(x[0], std::max(x[1], x[2])) + 0.5f));
		const int top = std::max(0, (int)ceilf(std::min(y[0], std::min(y[1], y[2])) - 0.5f)), bottom = std::min(EDGE - 1, (int)floorf(std::max(y[0], std::max(y[1], y[2])) + 0.5f));
		for (int row = top; row <= bottom; row++)
		{
			for (int column = left; column <= right; column++)
			{
				const float b = ((column - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (row - y[0])) / area, c = ((x[1] - x[0]) * (row - y[0]) - (column - x[0]) * (y[1] - y[0])) / area, a = 1.0f - b - c;
				const float outside = -0.01f;
				if (a < outside || b < outside || c < outside)
					continue;
				const int point = row * EDGE + column;
				m_isUsed[point] = true;
				for (i = 0; i < 3; i++)
					m_map[point * 3 + i] = at[0][i] * a + at[1][i] * b + at[2][i] * c + (i == 1 ? 0.1f : 0.0f);
			}
		}
	}
};

// The points between the parts of the light map take the mean of those beside them, as pixels at the edges are mixed with them
void Spread(std::vector<float> &sun, std::vector<bool> &isUsed)
{
	for (int turn = 0; turn < 3; turn++)
	{
		std::vector<bool> before = isUsed;
		for (int y = 1; y < EDGE - 1; y++)
		{
			for (int x = 1; x < EDGE - 1; x++)
			{
				const int point = y * EDGE + x, beside[4] = { point - 1, point + 1, point - EDGE, point + EDGE };
				if (before[point])
					continue;
				float sum = 0.0f;
				int count = 0;
				for (int i = 0; i < 4; i++)
				{
					if (before[beside[i]])
					{
						sum += sun[beside[i]];
						count++;
					}
				}
				if (count)
				{
					sun[point] = sum / count;
					isUsed[point] = true;
				}
			}
		}
	}
}
// at: 0 to 1
float Mix(const float *values, int size, int step, float atX, float atY)
{
	const float x = Limit(atX * size - 0.5f, 0.0f, size - 1.001f), y = Limit(atY * size - 0.5f, 0.0f, size - 1.001f);
	const int left = (int)x, top = (int)y;
	const float *from = values + (top * size + left) * step, partX = x - left, partY = y - top;
	return (from[0] * (1.0f - partX) + from[step] * partX) * (1.0f - partY) + (from[size * step] * (1.0f - partX) + from[(size + 1) * step] * partX) * partY;
}

// DXT3, as ReadBlock in Shadows.cpp reads it
void ReadBlock(const unsigned char *block, float (*pixels)[4])
{
	const int colors[2] = { block[8] | block[9] << 8, block[10] | block[11] << 8 };
	static const int parts[4] = { 3, 0, 2, 1 };
	for (int i = 0; i < 16; i++)
	{
		const int part = parts[block[12 + i / 4] >> i % 4 * 2 & 3];
		const float share = part / 3.0f;
		pixels[i][0] = ((colors[0] >> 11) * share + (colors[1] >> 11) * (1.0f - share)) / 31.0f;
		pixels[i][1] = ((colors[0] >> 5 & 63) * share + (colors[1] >> 5 & 63) * (1.0f - share)) / 63.0f;
		pixels[i][2] = ((colors[0] & 31) * share + (colors[1] & 31) * (1.0f - share)) / 31.0f;
		pixels[i][3] = (block[i / 2] >> i % 2 * 4 & 15) / 15.0f;
	}
}
int Pack(const float *color)
{
	return (int)(Limit(color[0], 0.0f, 1.0f) * 31.0f + 0.5f) << 11 | (int)(Limit(color[1], 0.0f, 1.0f) * 63.0f + 0.5f) << 5 | (int)(Limit(color[2], 0.0f, 1.0f) * 31.0f + 0.5f);
}
void WriteBlock(unsigned char *block, const float (*pixels)[4])
{
	int low = 0, high = 0, i;
	float sums[16];
	memset(block, 0, 16);
	for (i = 0; i < 16; i++)
	{
		sums[i] = pixels[i][0] * 0.3f + pixels[i][1] * 0.6f + pixels[i][2] * 0.1f;
		low = sums[i] < sums[low] ? i : low;
		high = sums[i] > sums[high] ? i : high;
		block[i / 2] |= (unsigned char)((int)(Limit(pixels[i][3], 0.0f, 1.0f) * 15.0f + 0.5f) << i % 2 * 4);
	}
	const int colors[2] = { Pack(pixels[high]), Pack(pixels[low]) };
	for (i = 0; i < 4; i++)
		block[8 + i] = (unsigned char)(colors[i / 2] >> i % 2 * 8);
	const float range = std::max(sums[high] - sums[low], 1.0e-5f);
	static const int numbers[4] = { 1, 3, 2, 0 };		// from dark to bright
	for (i = 0; i < 16; i++)
		block[12 + i / 4] |= (unsigned char)(numbers[(int)((sums[i] - sums[low]) / range * 3.0f + 0.5f)] << i % 4 * 2);
}

void ChangeGround(IDirect3DTexture9 *texture, const std::vector<float> &sun)
{
	D3DSURFACE_DESC desc;
	D3DLOCKED_RECT locked;
	if (FAILED(texture->GetLevelDesc(0, &desc)) || desc.Format != D3DFMT_DXT3 || desc.Width != desc.Height)
		return;
	static float strengths[SUN_MAP_SIZE * SUN_MAP_SIZE][4];
	float middle[3], factors[3], skies[3], block[16][4];
	int i, x, y, size = desc.Width;
	PortMeasureSun(texture, strengths, middle);
	for (i = 0; i < 3; i++)
	{
		// The strength of the sun was measured, so only the change of both counts
		factors[i] = s_new.m_sun[i] * s_new.m_direction[1] / s_new.m_sky[i] / (s_old.m_sun[i] * s_old.m_direction[1] / s_old.m_sky[i]);
		skies[i] = ToNumber(s_new.m_sky[i] / s_old.m_sky[i]);
	}
	if (FAILED(texture->LockRect(0, &locked, NULL, 0)))
		return;
	std::vector<float> pixels(size * size * 4);
	for (y = 0; y < size; y += 4)
	{
		for (x = 0; x < size; x += 4)
		{
			ReadBlock((const unsigned char *)locked.pBits + y / 4 * locked.Pitch + x * 4, block);
			float olds[3], news[3];
			for (i = 0; i < 3; i++)
			{
				olds[i] = Mix(&strengths[0][i], SUN_MAP_SIZE, 4, (x + 2.0f) / size, (y + 2.0f) / size);
				news[i] = ToNumber((ToLight(1.0f + olds[i]) - 1.0f) * factors[i] + 1.0f) - 1.0f;
			}
			for (int j = 0; j < 16; j++)
			{
				float *pixel = &pixels[((y + j / 4) * size + x + j % 4) * 4];
				pixel[3] = Mix(&sun[0], EDGE, 1, (x + j % 4 + 0.5f) / size, (y + j / 4 + 0.5f) / size);
				for (i = 0; i < 3; i++)
					pixel[i] = Limit(block[j][i] / (1.0f + olds[i] * block[j][3]) * skies[i] * (1.0f + news[i] * pixel[3]), 0.0f, 1.0f);
			}
		}
	}
	texture->UnlockRect(0);
	for (int level = 0; level < (int)texture->GetLevelCount(); level++)
	{
		if (level)
		{
			if (size < 2)
				break;
			size /= 2;
			for (y = 0; y < size; y++)
			{
				for (x = 0; x < size; x++)
				{
					for (i = 0; i < 4; i++)
					{
						const float *from = &pixels[(y * 2 * size * 2 + x * 2) * 4 + i];
						pixels[(y * size + x) * 4 + i] = (from[0] + from[4] + from[size * 8] + from[size * 8 + 4]) * 0.25f;
					}
				}
			}
		}
		if (FAILED(texture->LockRect(level, &locked, NULL, 0)))
			break;
		for (y = 0; y < size; y += 4)
		{
			for (x = 0; x < size; x += 4)
			{
				for (int j = 0; j < 16; j++)
					memcpy(block[j], &pixels[(std::min(y + j / 4, size - 1) * size + std::min(x + j % 4, size - 1)) * 4], sizeof(block[j]));
				WriteBlock((unsigned char *)locked.pBits + y / 4 * locked.Pitch + x * 4, block);
			}
		}
		texture->UnlockRect(level);
	}
}

// A part of the sun for what is round or full of leaves
const float SOME_SUN = 0.35f;

}

int PortChooseDaylight(LuaValue &lightings, const char *stage, int weather)
{
	s_isChanged = false;
	s_seen.clear();
	if (GetPortOption(OPTION_DAYLIGHT) <= 0.0f || (!PortHasDynamicShadows() && !g_direct3DDevice->HasOwnWorld()) || strstr(stage, "Menu"))
		return weather;
	int choice = (int)GetPortOption(OPTION_DAYLIGHT);
	if (choice == 3)
	{
		// The next of those that the track has: no race looks like the one before. Not GetRandomFloat, the simulation counts on its numbers
		static unsigned int turn = (unsigned int)time(NULL);
		int choices[3] = { 0 }, count = 1;
		for (int i = 1; i <= 2; i++)
		{
			const int number = i == 1 ? 0 : 2;
			if (HasSky(lightings, number, weather) && (i == 1 || count == 1 || !IsSame(lightings[1], lightings[3])))
				choices[count++] = i;
		}
		choice = choices[turn++ % count];
	}
	const int other = choice == 2 ? 2 : 0;
	if (!choice || !HasSky(lightings, other, weather))
		return weather;
	s_number = other;
	s_isDusk = _strnicmp(lightings[other + 1].GetString("Atmosphere"), "clear", 5) != 0;
	s_old = Read(lightings[weather + 1]);
	s_new = Read(lightings[other + 1]);
	// Half of what a darker sky takes away is given back, as eyes do: else nothing can be seen in the shade of a forest
	const float dark = (s_new.m_sky[0] + s_new.m_sky[1] + s_new.m_sky[2]) / (s_old.m_sky[0] + s_old.m_sky[1] + s_old.m_sky[2]);
	for (int i = 0; i < 3 && dark < 1.0f; i++)
	{
		s_new.m_sky[i] /= sqrtf(dark);
		s_new.m_sun[i] /= sqrtf(dark);
	}
	s_isChanged = true;
	return other;
}

void PortChangeLightMap(Texture *texture)
{
	if (s_isChanged && !s_seen.empty() && texture && texture->m_unk8 == TEXTURE_2D && strstr(texture->m_name.c_str(), "lightmap1_w"))
		ChangeGround((IDirect3DTexture9 *)((DeviceTexture *)texture)->m_texture, s_seen);
}

void PortGetPaintedSky(float *color)
{
	for (int i = 0; i < 3; i++)
		color[i] = ToNumber(s_old.m_sky[i]);
}

bool PortIsDusk() { return s_isChanged && s_isDusk; }
int PortGetDaylight() { return s_isChanged ? s_number + 1 : 0; }

void PortChangePlant(DWORD &color)
{
	if (s_isChanged && !g_direct3DDevice->HasOwnWorld())
		color = ChangeColor(color, SOME_SUN, SOME_SUN);
}

void PortChangeDaylight(Scene *scene, TrackObjects *objects, const ModelBuffer *buffers, int numBuffers, int numLeafColors, int numTreePictures)
{
	if (!s_isChanged || g_direct3DDevice->HasOwnWorld())		// that one makes the light itself
		return;
	int i, j;
	std::vector<ProbeTriangle> triangles;
	PortCollectTriangles(objects, buffers, numBuffers, triangles);
	PortStartSunRays(triangles);

	Collector collector;
	collector.m_map.resize(EDGE * EDGE * 3);
	collector.m_isUsed.resize(EDGE * EDGE);
	collector.m_hasNormals = GetPortOption(OPTION_RELIEF) > 0.0f || GetPortOption(OPTION_MATERIALS) > 0.0f;		// as in PortAddNormals
	PortVisitTrack(objects, buffers, numBuffers, collector);
	std::vector<unsigned char> seen[2];
	for (i = 0; i < 2; i++)
		PortTraceSun(i ? s_new.m_direction : s_old.m_direction, collector.m_places, seen[i]);
	std::vector<DWORD> colors(collector.m_colors.size());
	for (i = 0; i < (int)colors.size(); i++)
	{
		float suns[2] = { 0.0f, 0.0f };
		for (j = 0; j < RAYS * 2; j++)
			suns[j / RAYS] += seen[j / RAYS][i * RAYS + j % RAYS] * collector.m_facing[j / RAYS][i] / RAYS;
		memcpy(&colors[i], collector.m_colors[i], sizeof(DWORD));
		colors[i] = ChangeColor(colors[i], suns[0], suns[1]);
	}
	// What was found is in memory that is only there while it is locked
	for (i = 0; i < numBuffers; i++)
	{
		if (buffers[i].m_type == BUFFER_VERTICES)
			buffers[i].m_vertices->Lock(0, 0, 0);
	}
	for (i = 0; i < (int)colors.size(); i++)
		memcpy(collector.m_colors[i], &colors[i], sizeof(DWORD));
	for (i = 0; i < numBuffers; i++)
	{
		if (buffers[i].m_type == BUFFER_VERTICES)
			buffers[i].m_vertices->Unlock();
	}

	std::vector<unsigned char> points;
	PortTraceSun(s_new.m_direction, collector.m_map, points);
	PortEndSunRays();
	std::vector<float> sun(EDGE * EDGE);
	for (i = 0; i < EDGE * EDGE; i++)
		sun[i] = collector.m_isUsed[i] && points[i] ? 1.0f : 0.0f;
	Spread(sun, collector.m_isUsed);
	if (scene->m_shadowMap)		// for the cars, over the same places
	{
		const Image &map = *scene->m_shadowMap;
		for (i = 0; i < map.m_height; i++)
		{
			for (j = 0; j < map.m_width; j++)
				((unsigned char *)map.m_pixels)[i * map.m_width + j] = (unsigned char)(Mix(&sun[0], EDGE, 1, (j + 0.5f) / map.m_width, (i + 0.5f) / map.m_height) * 255.0f + 0.5f);
		}
	}

	s_seen.swap(sun);		// the pixels of the light map are read later

	for (i = 0; i < numLeafColors; i++)
		objects->m_leafColors[i].m_value = ChangeColor(objects->m_leafColors[i].m_value, SOME_SUN, SOME_SUN);
	for (i = 0; i < numTreePictures; i++)
		objects->m_treePictures[i].m_color = ChangeColor(objects->m_treePictures[i].m_color, SOME_SUN, SOME_SUN);
}
