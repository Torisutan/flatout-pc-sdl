// The scene as the sun sees it, for the shadows of everything on everything (shadows.h).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include "Camera.h"
#include "Car.h"
#include "DeviceTexture.h"
#include "DynamicObject.h"
#include "Light.h"
#include "ParticleSystem.h"
#include "Race.h"
#include "RenderDevice.h"
#include "SceneRenderer.h"
#include "Shader.h"
#include "TrackNodes.h"
#include "TrackObject.h"
#include "VectorTools.h"
#include "occlusion.h"
#include "options.h"
#include "reflections.h"
#include "shadows.h"
#include "ruts.h"
#include "dirt.h"
#include "daylight.h"
#include "probes.h"
#include "temporal.h"
#include "weather.h"

namespace
{

const int MAX_VIEWS = 4;
UINT s_mapSize = 2048;		// half of that for more than one player, and on a Raspberry Pi 4, which cannot draw into a picture larger than 4096x4096
const float HALF_SIZES[NUM_SHADOW_MAPS] = { 14.0f, 50.0f, 180.0f, 10.0f, 45.0f, 45.0f };		// meters
const float ABOVE = 400.0f, BELOW = 300.0f;		// what throws shadows, from the camera along the light
const float UNDER_STEP = 0.15f, UNDER_HEIGHT = 1.2f, UNDER_STRENGTH = 0.65f;		// meters, meters, part of the light
const float SHADOW_END = 260.0f, SHADOW_FADE = 60.0f;

// Around what the camera sees of the ground nearby. Moves in whole points of the map, otherwise the edges of the shadows crawl
void SetLightView(CameraView &light, const Matrix &sun, const CameraView *view, float halfSize)
{
	const Vector3 &eye = *(const Vector3 *)view->m_worldMatrix.m[3];
	Vector3 ahead = *(const Vector3 *)view->m_worldMatrix.m[2];
	Vector3 center = eye + ahead * (halfSize * 0.75f);
	light.m_matrix = sun;
	light.m_matrix.SetPosition(eye);		// the distances for the detail are those from the camera
	light.m_worldMatrix = light.m_matrix;
	const Vector3 &right = *(const Vector3 *)sun.m[0], &up = *(const Vector3 *)sun.m[1];
	float point = halfSize * 2.0f / s_mapSize;
	float x = floorf(center.Dot(right) / point) * point - eye.Dot(right), y = floorf(center.Dot(up) / point) * point - eye.Dot(up);
	light.m_volume.m_left = x - halfSize;
	light.m_volume.m_right = x + halfSize;
	light.m_volume.m_bottom = y - halfSize;
	light.m_volume.m_top = y + halfSize;
	light.m_volume.m_near = -ABOVE;
	light.m_volume.m_far = BELOW;
	light.m_volume.m_orthographic = 1;
	light.m_nearClipping = view->m_nearClipping;
	light.m_farClipping = view->m_farClipping;
	light.m_fov = view->m_fov;
	light.m_aspectRatio = 1.0f;
}

void DrawMoving(DrawLists *lists)
{
	lists->DrawLayer(0);
	lists->DrawLayer(1);
	lists->DrawLayer(2);
	lists->DrawLayer(6);
	lists->DrawSkins(SKIN_LAYER);
}

void DrawStill(DrawLists *lists, const TrackObjects *objects)
{
	lists->DrawLayer(3);
	lists->DrawLayer(0);
	lists->DrawLayer(1);
	g_direct3DDevice->SetRenderState(D3DRS_PORT_SHADOWS, SHADOWS_SOFT);		// nets and panes
	lists->DrawLayer(6);
	lists->DrawLayer(19);
	g_direct3DDevice->SetRenderState(D3DRS_PORT_SHADOWS, SHADOWS_NONE);
	if (!objects)
		return;
	lists->DrawWithMaterial(10, objects->m_trunkMaterials[0]);
	lists->DrawTransparentWithMaterial(objects->m_branchMaterials[1], 12);
	lists->DrawTransparentWithMaterial(objects->m_branchMaterials[0], 11);
	lists->DrawFarTrees(16, objects->m_farTreeMaterials[1]);
	lists->DrawFarTrees(15, objects->m_farTreeMaterials[0]);
	lists->DrawLeaves(14, objects->m_leafMaterials[1]);
	lists->DrawLeaves(13, objects->m_leafMaterials[0]);
}

ShadowValues s_values[MAX_VIEWS];
float s_depth[MAX_VIEWS][2];
bool s_drawn;

enum
{
	TRACK_PART = 11,		// SceneNode::m_unk4
	TREE = 12,
	OBJECT = 6				// also in the largest map of the track, because those of moving things end nearer. Where it lies is only seen from there on
};

// The track does not move, so its maps are drawn again only when the camera has come a part of their size further
struct StillMap
{
	std::string m_track;
	Vector3 m_center, m_sun;
	float m_drawDistance;
};
StillMap s_stillMaps[MAX_VIEWS][NUM_STATIC_MAPS];

bool IsStillGood(int index, int map, const Matrix &sun, const CameraView *view)
{
	StillMap &still = s_stillMaps[index][map];
	const Vector3 &direction = *(const Vector3 *)sun.m[2];
	Vector3 center = *(const Vector3 *)view->m_worldMatrix.m[3] + *(const Vector3 *)view->m_worldMatrix.m[2] * (HALF_SIZES[map] * 0.75f);
	const char *track = g_scene->m_path.c_str();
	float limit = HALF_SIZES[map] * 0.2f;
	if (g_direct3DDevice->HasShadowMap(index * NUM_SHADOW_MAPS + map) && still.m_track == track && still.m_drawDistance == g_drawDistance
		&& (still.m_center - center).LengthSquared() < limit * limit && (still.m_sun - direction).LengthSquared() < 1.0e-8f)
		return true;
	still.m_track = track;
	still.m_center = center;
	still.m_sun = direction;
	still.m_drawDistance = g_drawDistance;
	return false;
}

// DXT3: 4 bits of alpha for each pixel, then two colours with 5, 6 and 5 bits and 2 bits for each pixel between them. To red, green, blue and alpha
void ReadBlock(const unsigned char *block, unsigned char *pixels, int width)
{
	int ends[2][3], i;
	for (i = 0; i < 2; i++)
	{
		int color = block[8 + i * 2] | block[9 + i * 2] << 8;
		ends[i][0] = (color >> 11) * 255 / 31;
		ends[i][1] = (color >> 5 & 63) * 255 / 63;
		ends[i][2] = (color & 31) * 255 / 31;
	}
	static const int parts[4] = { 3, 0, 2, 1 };
	for (i = 0; i < 16; i++)
	{
		unsigned char *pixel = pixels + (i / 4 * width + i % 4) * 4;
		int part = parts[block[12 + i / 4] >> i % 4 * 2 & 3];
		for (int c = 0; c < 3; c++)
			pixel[c] = (unsigned char)((ends[0][c] * part + ends[1][c] * (3 - part)) / 3);
		pixel[3] = (unsigned char)((block[i / 2] >> i % 2 * 4 & 15) * 17);
	}
}

// The logarithms for each colour and their number, of all cells above and to the left, so that those of any rectangle take four of them
struct SunSums
{
	enum { CELLS = SUN_MAP_SIZE };
	double m_sums[CELLS + 1][CELLS + 1][4];

	void Add(int x, int y, int color, float value) { m_sums[y + 1][x + 1][color] += value; }
	void Finish()
	{
		for (int y = 1; y <= CELLS; y++)
		{
			for (int x = 1; x <= CELLS; x++)
			{
				for (int i = 0; i < 4; i++)
					m_sums[y][x][i] += m_sums[y - 1][x][i] + m_sums[y][x - 1][i] - m_sums[y - 1][x - 1][i];
			}
		}
	}
	// The means as far around a cell as it takes to find enough. false: there are not so many
	bool GetMeans(int x, int y, int enough, float *means) const
	{
		for (int reach = 1; reach < CELLS; reach++)
		{
			int left = max(0, x - reach), top = max(0, y - reach), right = min((int)CELLS, x + reach + 1), bottom = min((int)CELLS, y + reach + 1), i;
			double sum[4];
			for (i = 0; i < 4; i++)
				sum[i] = m_sums[bottom][right][i] - m_sums[top][right][i] - m_sums[bottom][left][i] + m_sums[top][left][i];
			if (sum[3] < enough)
				continue;
			for (i = 0; i < 3; i++)
				means[i] = (float)(sum[i] / sum[3]);
			return true;
		}
		return false;
	}
};

// How much brighter than in the shade the ground is in the sun: the mean of the places in the light map where one lies beside the other, as a small picture over the
// light map, because the derbies have twice as much in the arena and five times as much around it.
// The colour comes from many more places than the brightness: it is the same nearly everywhere, but where the ground beside a shadow has another one, a few places gave
// blue or green shadows. Not more than MOST_SUN: the painters made the shade around the derbies so dark that a car had a black shadow there
const float MOST_SUN = 1.0f;
void MeasureSun(IDirect3DTexture9 *texture, float (*result)[4], float *middle)
{
	const int DISTANCE = 6, CELLS = SUN_MAP_SIZE, ENOUGH = 100, MANY = 10000;		// pixels, cells in a row, places for a mean that counts
	static SunSums sums;
	memset(&sums, 0, sizeof(sums));
	D3DSURFACE_DESC desc;
	D3DLOCKED_RECT locked;
	int i, x, y;
	if (SUCCEEDED(texture->GetLevelDesc(0, &desc)) && desc.Format == D3DFMT_DXT3 && SUCCEEDED(texture->LockRect(0, &locked, NULL, D3DLOCK_READONLY)))
	{
		int width = desc.Width & ~3, height = desc.Height & ~3;
		std::vector<unsigned char> pixels(width * height * 4);
		for (y = 0; y < height; y += 4)
		{
			for (x = 0; x < width; x += 4)
				ReadBlock((const unsigned char *)locked.pBits + y / 4 * locked.Pitch + x * 4, &pixels[(y * width + x) * 4], width);
		}
		float logs[256];
		for (i = 0; i < 256; i++)
			logs[i] = logf(i + 2.0f);
		for (y = 0; y + DISTANCE < height; y++)
		{
			const unsigned char *here = &pixels[y * width * 4];
			for (x = 0; x + DISTANCE < width; x++, here += 4)
			{
				if (here[3] != 0 && here[3] != 255)
					continue;
				for (int side = 0; side < 2; side++)
				{
					const unsigned char *other = here + (side ? width : 1) * DISTANCE * 4;
					if (other[3] != 255 - here[3])
						continue;
					int column = x * CELLS / width, row = y * CELLS / height;
					sums.Add(column, row, 3, 1.0f);
					for (i = 0; i < 3; i++)
						sums.Add(column, row, i, here[3] ? logs[here[i]] - logs[other[i]] : logs[other[i]] - logs[here[i]]);
				}
			}
		}
		texture->UnlockRect(0);
	}
	sums.Finish();
	middle[0] = middle[1] = middle[2] = 0.0f;
	for (y = 0; y < CELLS; y++)
	{
		for (x = 0; x < CELLS; x++)
		{
			float close[3], wide[3] = { 1.0f, 1.0f, 1.0f };
			bool found = sums.GetMeans(x, y, ENOUGH, close);
			sums.GetMeans(x, y, MANY, wide);
			float *cell = result[y * CELLS + x];
			for (i = 0; i < 3; i++)
			{
				cell[i] = 0.6f;		// about that of most tracks
				if (found)
					cell[i] = max(0.0f, expf((close[0] + close[1] + close[2]) * max(0.0f, wide[i]) / max(0.05f, wide[0] + wide[1] + wide[2])) - 1.0f);
			}
			const float all = (cell[0] + cell[1] + cell[2]) / 3.0f, part = all > MOST_SUN ? MOST_SUN / all : 1.0f;
			for (i = 0; i < 3; i++)
			{
				cell[i] *= part;
				middle[i] += cell[i] / (CELLS * CELLS);
			}
		}
	}
}

void FindSun(const DrawList &ground)
{
	static std::string last;		// the track, a new one can be at the same address
	static int before;
	if (before != PortGetDaylight())
		last.clear();
	before = PortGetDaylight();
	for (const DrawEntry *entry = ground.m_begin; entry != ground.m_end; entry++)
	{
		const DeviceTexture *map = (const DeviceTexture *)entry->m_call->m_material->m_texture;
		if (last == g_scene->m_path.c_str())
			return;
		if (!map || map->m_unk8 != TEXTURE_2D)
			continue;
		last = g_scene->m_path.c_str();
		static float result[SUN_MAP_SIZE * SUN_MAP_SIZE][4];
		float middle[3];
		MeasureSun((IDirect3DTexture9 *)map->m_texture, result, middle);
		for (int view = 0; view < MAX_VIEWS; view++)
			memcpy(s_values[view].m_sun, middle, sizeof(middle));
		g_direct3DDevice->SetSunMap(result[0]);
		if (getenv("FLATOUT_STATS"))
			fprintf(stderr, "sun %.2f %.2f %.2f\n", s_values[0].m_sun[0], s_values[0].m_sun[1], s_values[0].m_sun[2]);
		return;
	}
}

}

void PortMeasureSun(IDirect3DTexture9 *texture, float (*result)[4], float *middle) { MeasureSun(texture, result, middle); }

bool g_drawsShadowMap;
float g_shadowMapDepth = 0.0f;

bool PortHasDynamicShadows()
{
	return g_direct3DDevice->HasShadowMaps() && GetPortOption(OPTION_DYNAMIC) > 0.0f;
}

const ShadowValues *PortGetShadowValues(int view) { return s_drawn && view < MAX_VIEWS ? &s_values[view] : NULL; }

void PortSetShadows(ShadowReceiver receiver, int view)
{
	if (!PortHasDynamicShadows())
		return;
	if (receiver && s_drawn)
	{
		PortGetLastPicture(view, s_values[view].m_screen);
		s_values[view].m_light[3] = s_depth[view][0];
		s_values[view].m_screen[3] = PortHasDepth() ? s_depth[view][1] : 0.0f;
		PortGetWeather(s_values[view].m_snow);
		PortGetPuddles(s_values[view].m_puddles);
		g_direct3DDevice->SetShadowValues(s_values[view]);
		g_direct3DDevice->SetSurroundings(PortGetSurroundings(view));
		if (receiver == SHADOWS_GROUND)
			g_direct3DDevice->UseRuts(view);
	}
	PortUseDirt(s_drawn && receiver == SHADOWS_LIT);
	PortUseProbes(s_drawn && receiver == SHADOWS_LIT);
	g_direct3DDevice->SetRenderState(D3DRS_PORT_SHADOWS, s_drawn ? receiver : SHADOWS_NONE);
}

namespace
{

bool DrawMaps(SceneRenderer *renderer, const CameraView *view, int index, int numViews)
{
	RenderDevice *device = g_renderDevice;
	Scene *scene = g_scene;
	const Matrix &sun = renderer->m_light.m_matrix;
	ShadowValues &values = s_values[index];
	static CameraView light;
	Matrix upwards = sun;
	upwards.m[0][0] = 1.0f;
	upwards.m[1][2] = -1.0f;
	upwards.m[2][1] = 1.0f;
	upwards.m[0][1] = upwards.m[0][2] = upwards.m[1][0] = upwards.m[1][1] = upwards.m[2][0] = upwards.m[2][2] = 0.0f;
	for (int map = 0; map < NUM_SHADOW_MAPS; map++)
	{
		if (map < NUM_STATIC_MAPS && IsStillGood(index, map, sun, view))
			continue;
		SetLightView(light, map == UNDER_MAP ? upwards : sun, view, HALF_SIZES[map]);
		if (FAILED(g_direct3DDevice->BeginShadowMap(index * NUM_SHADOW_MAPS + map, s_mapSize, numViews * NUM_SHADOW_MAPS)))
			return false;
		device->ResetWorldMatrix();
		device->SetCameraMatrix(light.m_worldMatrix);
		device->SetProjection(light.m_volume);
		renderer->m_visible.Clear();
		scene->m_nodes.FindAllVisible(&light, (VisibleSector **)&renderer->m_visible.m_end, 256.0f);
		DrawLists *lists = renderer->m_drawLists;
		lists->Clear();
		VisibleSector *visible = (VisibleSector *)renderer->m_visible.m_begin;
		for (int count = renderer->m_visible.GetCount(); count > 0; count--, visible++)
		{
			int type = visible->m_node->m_unk4;
			bool still = type == TRACK_PART || type == TREE;
			if (still == (map < NUM_STATIC_MAPS) || (type == OBJECT && map == NUM_STATIC_MAPS - 1))
				visible->m_node->Draw(&light, visible->m_planes, lists->m_lists);
		}
		if (!map && !index)
			FindSun(lists->m_lists[3]);
		if (map < NUM_STATIC_MAPS)
			DrawStill(lists, scene->m_objects);
		else
		{
			DrawMoving(lists);
			if (map != UNDER_MAP)
			{
				g_direct3DDevice->SetRenderState(D3DRS_PORT_SHADOWS, SHADOWS_SOFT);
				g_particleRenderer.DrawUncounted(&light, &scene->m_unkE80, 0.0f, NULL);
				g_direct3DDevice->SetRenderState(D3DRS_PORT_SHADOWS, SHADOWS_NONE);
			}
		}
		device->ResetWorldMatrix();

		Matrix inverse, projection, product;
		inverse.SetInverseColumn(0, light.m_worldMatrix);
		inverse.SetInverseColumn(1, light.m_worldMatrix);
		inverse.SetInverseColumn(2, light.m_worldMatrix);
		inverse.SetLastColumn();
		light.m_volume.GetProjection(projection);
		product.SetFullProduct(inverse, projection);
		if (map != UNDER_MAP)
			product.m[3][2] -= (0.03f + HALF_SIZES[map] * 2.0f / s_mapSize) / (ABOVE + BELOW);		// a little nearer to the light, against spots on lit faces
		memcpy(values.m_toLight[map], product.m, sizeof(product.m));
	}
	memcpy(values.m_camera, view->m_worldMatrix.m, sizeof(values.m_camera));
	values.m_volume[0] = view->m_volume.m_right / view->m_volume.m_near;
	values.m_volume[1] = view->m_volume.m_top / view->m_volume.m_near;
	memcpy(values.m_light, &g_unk6C49A0, sizeof(values.m_light));
	const OcclusionValues depth = PortGetDepthValues(view->m_volume);
	s_depth[index][0] = depth.m_volume[2];
	s_depth[index][1] = depth.m_volume[3];
	values.m_viewport[2] = SHADOW_END - SHADOW_FADE;
	values.m_viewport[3] = 1.0f / SHADOW_FADE;
	values.m_under[0] = UNDER_STEP / (HALF_SIZES[UNDER_MAP] * 2.0f);
	values.m_under[1] = UNDER_HEIGHT / (ABOVE + BELOW);
	values.m_under[2] = UNDER_STRENGTH;
	values.m_sun[3] = (float)(index * NUM_SHADOW_MAPS);
	values.m_under[3] = (float)PortTakeLamps(view, values.m_lamps);
	return true;
}

}

void PortDrawShadowMaps(SceneRenderer *renderer, CameraView **views, int numViews)
{
	s_drawn = false;
	if (!PortHasDynamicShadows() || numViews > MAX_VIEWS)
		return;
	s_mapSize = (numViews > 1 ? 1024 : 2048) >> PortIsWeakComputer();
	int i;
	for (i = 0; g_race && i < g_race->GetNumPlayers(); i++)
	{
		if (g_race->GetPlayer(i)->m_car)
			g_race->GetPlayer(i)->m_car->SetViewMode(1);		// also when the camera is in it
	}
	g_drawsShadowMap = true;
	g_shadowMapDepth = ABOVE;
	s_drawn = true;
	PortFindLamps();
	PortSendRuts(views, numViews);
	PortFindDirtyCars();
	for (i = 0; i < numViews; i++)
		s_drawn = s_drawn && DrawMaps(renderer, views[i], i, numViews);
	g_drawsShadowMap = false;
	g_shadowMapDepth = 0.0f;
	g_direct3DDevice->EndShadowMaps();
	renderer->m_drawLists->Clear();
}
