// The track for LightProbes.cpp, and the light of the probes for what is drawn, see probes.h
#include "probes.h"
#include <math.h>
#include <string.h>
#include "DeviceTexture.h"
#include "LineBatch.h"
#include "Material.h"
#include "Model.h"
#include "RenderDevice.h"
#include "TrackNodes.h"
#include "TrackObject.h"
#include "Tree.h"
#include "materials.h"
#include "normals.h"
#include "options.h"
#include "shadows.h"

extern IDirect3DDevice9 *g_direct3DDevice;

namespace
{

const float LEAVES = 0.55f, HOLES = 0.5f;		// how much of the light they stop
bool s_isUsed = false, s_isSet = false;
const Matrix *s_place = NULL;

bool HasProbes() { return GetPortOption(OPTION_LIGHT) > 1.0f && PortHasDynamicShadows(); }

void SetColor(ProbeTriangle &triangle, float red, float green, float blue)
{
	triangle.m_color[0] = red;
	triangle.m_color[1] = green;
	triangle.m_color[2] = blue;
}

// As light, not as numbers of a picture. The kind of surface is enough for what is thrown back from everywhere
void ChooseColor(const char *name, ProbeTriangle &triangle)
{
	String lower(name);
	for (size_t i = 0; i < lower.size(); i++)
		lower[i] = (char)tolower((unsigned char)lower[i]);
	const char *text = lower.c_str(), *end = strrchr(text, '/');
	text = end ? end + 1 : text;
	triangle.m_density = strncmp(text, "alpha_", 6) == 0 ? HOLES : 1.0f;
	switch (FindMaterial(text))
	{
	case MATERIAL_SNOW: SetColor(triangle, 0.65f, 0.68f, 0.72f); return;
	case MATERIAL_ICE: SetColor(triangle, 0.35f, 0.4f, 0.45f); return;
	case MATERIAL_TARMAC: SetColor(triangle, 0.12f, 0.12f, 0.12f); return;
	case MATERIAL_LOOSE: SetColor(triangle, 0.28f, 0.21f, 0.14f); return;
	case MATERIAL_MUD: SetColor(triangle, 0.17f, 0.125f, 0.08f); return;
	default: break;
	}
	if (strstr(text, "grass") || strstr(text, "forest") || strstr(text, "bush") || strstr(text, "field"))
		SetColor(triangle, 0.09f, 0.12f, 0.04f);
	else
		SetColor(triangle, 0.2f, 0.19f, 0.17f);
}

struct Collector : TrackVisitor
{
	std::vector<ProbeTriangle> m_triangles;
	const Material *m_material;
	ProbeTriangle m_next;

	void Visit(const DrawCall &call, const char *vertices, int size, int, const int *indices)
	{
		if (call.m_material != m_material)
		{
			m_material = call.m_material;
			// The ground has its light map first
			const Texture *texture = m_material->m_texture;
			if (texture && strstr(texture->m_name.c_str(), "lightmap") && m_material->m_unk4)
				texture = m_material->m_unk4;
			ChooseColor(texture ? texture->m_name.c_str() : "", m_next);
		}
		for (int i = 0; i < 3; i++)
			memcpy(m_next.m_corners[i], vertices + indices[i] * size, sizeof(m_next.m_corners[i]));
		m_triangles.push_back(m_next);
	}
	void AddQuad(const float corners[4][3])
	{
		static const int numbers[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
		for (int i = 0; i < 2; i++)
		{
			for (int j = 0; j < 3; j++)
				memcpy(m_next.m_corners[j], corners[numbers[i][j]], sizeof(corners[0]));
			m_triangles.push_back(m_next);
		}
	}
	// The crown is made of two upright pictures and one that lies in it, without the lowest part where the trunk is
	void AddTree(const TreePicture &picture)
	{
		const Vector3 &middle = picture.m_position;
		const float width = picture.m_halfWidth * 0.8f, low = middle.y - picture.m_halfHeight * 0.4f, high = middle.y + picture.m_halfHeight * 0.9f;
		SetColor(m_next, 0.06f, 0.08f, 0.03f);
		m_next.m_density = LEAVES;
		for (int i = 0; i < 2; i++)
		{
			const float x = i ? width : 0.0f, z = i ? 0.0f : width;
			const float corners[4][3] = { { middle.x - x, low, middle.z - z }, { middle.x + x, low, middle.z + z }, { middle.x + x, high, middle.z + z }, { middle.x - x, high, middle.z - z } };
			AddQuad(corners);
		}
		const float lying[4][3] = { { middle.x - width, middle.y, middle.z - width }, { middle.x + width, middle.y, middle.z - width }, { middle.x + width, middle.y, middle.z + width }, { middle.x - width, middle.y, middle.z + width } };
		AddQuad(lying);
	}
};

void Clear()
{
	static const float nothing[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	if (s_isSet)
		g_direct3DDevice->SetPixelShaderConstantF(PROBE_CONSTANT, nothing, 1);
	s_isSet = false;
}

float ToLight(float number) { return powf(number > 0.0f ? number : 0.0f, 2.2f); }

}

void PortCollectTriangles(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers, std::vector<ProbeTriangle> &triangles)
{
	Collector collector;
	collector.m_material = NULL;
	PortVisitTrack(objects, buffers, numBuffers, collector);
	for (int i = 0; i < objects->m_numTrees; i++)
	{
		if (objects->m_trees[i].m_far)
			collector.AddTree(*objects->m_trees[i].m_far);
	}
	triangles.swap(collector.m_triangles);
}

void PortMakeProbes(const Scene *scene, TrackObjects *objects, const ModelBuffer *buffers, int numBuffers)
{
	PortClearProbes();
	if (!HasProbes())
		return;
	std::vector<ProbeTriangle> triangles;
	PortCollectTriangles(objects, buffers, numBuffers, triangles);
	ProbeLight light;
	const float *direction = scene->m_lightMatrix.m[2], side = direction[1] < 0.0f ? -1.0f : 1.0f;		// the sun is never below
	const Vector4 &sun = scene->m_sunColor, &sky = scene->m_ambientColor;
	const float suns[3] = { sun.x, sun.y, sun.z }, skies[3] = { sky.x, sky.y, sky.z };
	for (int j = 0; j < 3; j++)
	{
		light.m_sunDirection[j] = direction[j] * side;
		const float dark = ToLight(skies[j] + suns[j] * scene->m_sunIntensity * 0.2f), more = ToLight(skies[j] + suns[j] * scene->m_sunIntensity) - dark;
		light.m_sun[j] = more / (dark > 0.02f ? dark : 0.02f);
		light.m_sun[j] = light.m_sun[j] < 8.0f ? light.m_sun[j] : 8.0f;
	}
	PortStartProbes(triangles, light);
}

void PortUseProbes(bool on)
{
	Clear();
	s_isUsed = on && HasProbes();
	s_place = NULL;
}

void PortSetProbe(const Matrix *place)
{
	if (!s_isUsed || (place && place == s_place))
		return;
	s_place = place;
	float values[NUM_PROBE_CONSTANTS][4];
	if (!place || !PortGetProbe(place->m[3], values))
	{
		Clear();
		return;
	}
	for (int i = 0; i < NUM_PROBE_CONSTANTS * 4; i++)
		values[i / 4][i % 4] *= PROBE_SCALE;
	if (values[0][0] < 0.001f)		// 0 is without
		values[0][0] = 0.001f;
	g_direct3DDevice->SetPixelShaderConstantF(PROBE_CONSTANT, values[0], NUM_PROBE_CONSTANTS);
	s_isSet = true;
}
