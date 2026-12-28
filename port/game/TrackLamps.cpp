// Lamps of the stadiums and streets, see tracklamps.h. Only reads the simulation.
#include "tracklamps.h"
#include <windows.h>
#include <d3d9.h>
#include <math.h>
#include <string.h>
#include <ctype.h>
#include <string>
#include <algorithm>
#include <vector>
#include "Camera.h"
#include "CarLights.h"
#include "DeviceBuffers.h"
#include "DeviceTexture.h"
#include "Image.h"
#include "LineBatch.h"
#include "Material.h"
#include "Model.h"
#include "RenderDevice.h"
#include "TrackNodes.h"
#include "TrackObject.h"
#include "VectorTools.h"
#include "daylight.h"
#include "normals.h"
#include "options.h"
#include "pathscene.h"
#include "shadows.h"

namespace
{

// Where the glass is in the textures
struct Glass { const char *m_texture; float m_left, m_top, m_right, m_bottom; };
const Glass GLASSES[] =
{
	{ "lightpoles_shared", 0.24f, 0.08f, 0.46f, 0.31f },
	{ "lightpoles_shared", 0.87f, 0.55f, 0.99f, 0.68f },
	{ "lightpoles_shared", 0.77f, 0.695f, 0.86f, 0.85f },
	{ "street_lamp_detail", 0.02f, 0.03f, 0.83f, 0.35f },
	{ "spot_lighta", 0.03f, 0.04f, 0.73f, 0.54f }
};
const int NUM_GLASSES = sizeof(GLASSES) / sizeof(GLASSES[0]);

struct TrackLamp
{
	Vector3 m_place, m_direction;	// in the space of the object
	const TrackObject *m_object;
	float m_size;					// about its width in meters
};
std::vector<TrackLamp> s_lamps;		// those of an object behind each other

struct Finder : TrackVisitor
{
	const TrackObject *m_object;
	const Material *m_material;
	bool m_isLamp;
	std::string m_name;		// of the texture, in small letters
	struct Piece { float m_middle[3], m_normal[3]; int m_kind; };	// normal: as long as twice the area
	std::vector<Piece> m_pieces;

	Finder() : m_object(NULL), m_material(NULL), m_isLamp(false) {}
	void Visit(const DrawCall &call, const char *vertices, int size, int, const int *indices)
	{
		if (call.m_material != m_material)
		{
			m_material = call.m_material;
			m_isLamp = false;
			m_name = m_material->m_texture ? m_material->m_texture->m_name.c_str() : "";
			for (size_t i = 0; i < m_name.size(); i++)
				m_name[i] = (char)tolower((unsigned char)m_name[i]);
			for (int i = 0; i < NUM_GLASSES; i++)
				m_isLamp |= m_name.find(GLASSES[i].m_texture) != std::string::npos;
		}
		if (!m_isLamp)
			return;
		const DWORD format = call.m_format;
		const int textureAt = 12 + (format & D3DFVF_NORMAL ? 12 : 0) + (format & D3DFVF_DIFFUSE ? 4 : 0) + (format & D3DFVF_SPECULAR ? 4 : 0);
		float at[3][3], uv[3][2], middle[2] = { 0.0f, 0.0f };
		int i;
		for (i = 0; i < 3; i++)
		{
			memcpy(at[i], vertices + indices[i] * size, sizeof(at[i]));
			memcpy(uv[i], vertices + indices[i] * size + textureAt, sizeof(uv[i]));
			middle[0] += uv[i][0] / 3.0f;
			middle[1] += uv[i][1] / 3.0f;
		}
		middle[0] -= floorf(middle[0]);
		middle[1] -= floorf(middle[1]);
		for (int kind = 0; kind < NUM_GLASSES; kind++)
		{
			const Glass &glass = GLASSES[kind];
			if (m_name.find(glass.m_texture) == std::string::npos || middle[0] < glass.m_left || middle[0] > glass.m_right || middle[1] < glass.m_top || middle[1] > glass.m_bottom)
				continue;
			Piece piece;
			piece.m_kind = kind;
			float a[3], b[3];
			for (i = 0; i < 3; i++)
			{
				piece.m_middle[i] = (at[0][i] + at[1][i] + at[2][i]) / 3.0f;
				a[i] = at[1][i] - at[0][i];
				b[i] = at[2][i] - at[0][i];
			}
			for (i = 0; i < 3; i++)
				piece.m_normal[i] = a[(i + 1) % 3] * b[(i + 2) % 3] - a[(i + 2) % 3] * b[(i + 1) % 3];
			m_pieces.push_back(piece);
			break;
		}
	}
	// Triangles beside each other are one glass
	void Finish()
	{
		std::vector<bool> isDone(m_pieces.size());
		for (size_t i = 0; i < m_pieces.size(); i++)
		{
			if (isDone[i])
				continue;
			std::vector<size_t> found(1, i);
			isDone[i] = true;
			TrackLamp lamp;
			float sum = 0.0f, normal[3] = { 0.0f, 0.0f, 0.0f };
			lamp.m_place = lamp.m_direction = Vector3(0.0f, 0.0f, 0.0f);
			for (size_t j = 0; j < found.size(); j++)
			{
				const Piece piece = m_pieces[found[j]];
				const float area = sqrtf(piece.m_normal[0] * piece.m_normal[0] + piece.m_normal[1] * piece.m_normal[1] + piece.m_normal[2] * piece.m_normal[2]) * 0.5f;
				sum += area;
				for (int k = 0; k < 3; k++)
				{
					(&lamp.m_place.x)[k] += piece.m_middle[k] * area;
					normal[k] += piece.m_normal[k];
				}
				for (size_t other = i + 1; other < m_pieces.size(); other++)
				{
					const Piece &next = m_pieces[other];
					const float x = next.m_middle[0] - piece.m_middle[0], y = next.m_middle[1] - piece.m_middle[1], z = next.m_middle[2] - piece.m_middle[2];
					if (isDone[other] || next.m_kind != piece.m_kind || x * x + y * y + z * z > 0.3f * 0.3f)
						continue;
					isDone[other] = true;
					found.push_back(other);
				}
			}
			const float length = sqrtf(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
			if (sum <= 0.0f || length <= 0.0f)
				continue;
			for (int k = 0; k < 3; k++)
			{
				(&lamp.m_place.x)[k] /= sum;
				(&lamp.m_direction.x)[k] = normal[k] / length;
			}
			lamp.m_object = m_object;
			lamp.m_size = sqrtf(sum);
			s_lamps.push_back(lamp);
		}
		m_pieces.clear();
	}
};

const float COLOR[3] = { 1.0f, 0.86f, 0.62f }, STRENGTH = 95.0f, REACH = 45.0f, PATH_STRENGTH = 2.5f;	// as light one meter away, meters
const int NEAREST = 10;			// heads that light the surroundings at once
const float MOVED = 0.3f;		// meters: a head that was hit is dark

bool Shines(const TrackObject &object)
{
	return (*(const Vector3 *)object.m_body.m_matrix.m[3] - object.m_startPosition).LengthSquared() < MOVED * MOVED;
}

struct Head
{
	Vector3 m_place, m_direction;
	float m_distance;
	bool operator<(const Head &other) const { return m_distance < other.m_distance; }
};

// A round white spot for the glare
Texture *GetSpot()
{
	static Texture *spot = NULL;
	if (spot)
		return spot;
	const int SIDE = 64;
	Image image(SIDE, SIDE, FORMAT_A8R8G8B8);
	for (int y = 0; y < SIDE; y++)
	{
		for (int x = 0; x < SIDE; x++)
		{
			const float right = (x + 0.5f) / SIDE * 2.0f - 1.0f, down = (y + 0.5f) / SIDE * 2.0f - 1.0f, rest = std::max(0.0f, 1.0f - sqrtf(right * right + down * down));
			const int shade = (int)(std::min(1.0f, rest * rest * rest * 0.7f + std::max(0.0f, rest - 0.7f) * 5.0f) * 255.0f);
			((DWORD *)image.m_pixels)[y * SIDE + x] = 0x01010101u * shade;
		}
	}
	spot = g_renderDevice->LoadTextureFromImage(NULL, &image, 0);
	return spot;
}

}

void PortFindTrackLamps(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers)
{
	s_lamps.clear();
	if (!PortIsDusk() || GetPortOption(OPTION_LAMPS) <= 0.0f)
		return;
	Finder finder;
	for (int i = 0; i < objects->m_objects.GetCount(); i++)
	{
		const TrackObject *object = objects->m_objects.Begin()[i];
		const LodSet &lods = object->m_node->m_lods;
		if (!lods.m_numLods)
			continue;
		finder.m_object = object;
		PortVisitModel(*lods.m_lods[0].m_model, buffers, numBuffers, finder);
		finder.Finish();
	}
}

void PortClearTrackLamps() { s_lamps.clear(); }

void PortTakeAllTrackLamps(std::vector<PathLamp> &lamps)
{
	for (size_t i = 0; i < s_lamps.size();)
	{
		const TrackObject &object = *s_lamps[i].m_object;
		size_t end = i;
		while (end < s_lamps.size() && s_lamps[end].m_object == &object)
			end++;
		const float strength = STRENGTH * PATH_STRENGTH / (end - i);		// the path tracer shows the ground darker than the other renderers do
		for (; i < end; i++)
		{
			if (!Shines(object))
				continue;
			PathLamp lamp;
			Vector3 place, direction;
			TransformPoint(place, s_lamps[i].m_place, object.m_body.m_matrix);
			Rotate(direction, s_lamps[i].m_direction, object.m_body.m_matrix);
			lamp.m_size = s_lamps[i].m_size * 0.5f;
			lamp.m_housing = lamp.m_size + 0.6f;		// the glass sits deep in it
			memcpy(lamp.m_place, &place, sizeof(lamp.m_place));
			memcpy(lamp.m_direction, &direction, sizeof(lamp.m_direction));
			lamp.m_reach = REACH;
			lamp.m_cone = 1.0f;
			for (int j = 0; j < 3; j++)
				lamp.m_color[j] = COLOR[j] * strength;
			lamps.push_back(lamp);
		}
	}
}

void PortTakeTrackGlows(std::vector<PathGlow> &glows)
{
	const float STRENGTH = 8.0f;
	for (size_t i = 0; i < s_lamps.size(); i++)
	{
		const TrackLamp &lamp = s_lamps[i];
		if (!Shines(*lamp.m_object))
			continue;
		PathGlow glow;
		Vector3 place, direction;
		TransformPoint(place, lamp.m_place, lamp.m_object->m_body.m_matrix);
		Rotate(direction, lamp.m_direction, lamp.m_object->m_body.m_matrix);
		memcpy(glow.m_place, &place, sizeof(glow.m_place));
		memcpy(glow.m_direction, &direction, sizeof(glow.m_direction));
		for (int j = 0; j < 3; j++)
		{
			glow.m_right[j] = glow.m_up[j] = 0.0f;
			glow.m_color[j] = COLOR[j] * STRENGTH;
		}
		glow.m_right[0] = glow.m_up[1] = lamp.m_size * 1.8f;
		glow.m_uv[0] = glow.m_uv[1] = 0.0f;
		glow.m_uv[2] = glow.m_uv[3] = 1.0f;
		glow.m_least = 0.3f;		// the glass shines a little to the side too
		glow.m_sharpness = 1.0f;
		glow.m_flags = PathGlow::TURNS;
		glow.m_texture = ((const DeviceTexture *)GetSpot())->m_texture;
		glows.push_back(glow);
	}
}

int PortTakeTrackLamps(const Vector3 &eye, LampValues *lamps)
{
	std::vector<Head> heads;
	for (size_t i = 0; i < s_lamps.size();)
	{
		const TrackObject &object = *s_lamps[i].m_object;
		Head head;
		Vector3 place(0.0f, 0.0f, 0.0f), direction(0.0f, 0.0f, 0.0f);
		int count = 0;
		for (; i < s_lamps.size() && s_lamps[i].m_object == &object; i++, count++)
		{
			place += s_lamps[i].m_place;
			direction += s_lamps[i].m_direction;
		}
		if (!Shines(object))
			continue;
		place *= 1.0f / count;
		TransformPoint(head.m_place, place, object.m_body.m_matrix);
		Rotate(head.m_direction, direction, object.m_body.m_matrix);
		Normalize(head.m_direction);
		head.m_distance = (head.m_place - eye).Length();
		heads.push_back(head);
	}
	std::sort(heads.begin(), heads.end());
	const int count = std::min((int)heads.size(), (int)NEAREST);
	const float farthest = (int)heads.size() > count ? heads[count].m_distance : 1.0e6f;
	for (int i = 0; i < count; i++)
	{
		// The last ones fade before others take their places
		const float strength = STRENGTH * std::min(1.0f, (farthest - heads[i].m_distance) / (farthest * 0.25f));
		memcpy(lamps[i].m_place, &heads[i].m_place, sizeof(Vector3));
		memcpy(lamps[i].m_direction, &heads[i].m_direction, sizeof(Vector3));
		lamps[i].m_place[3] = 1.0f / (REACH * REACH);
		lamps[i].m_direction[3] = 1.0f;
		for (int j = 0; j < 3; j++)
			lamps[i].m_color[j] = COLOR[j] * strength;
		lamps[i].m_color[3] = 0.0f;
	}
	return count;
}

// As DrawLamps in CarLights.cpp, but each glare turns to the camera
void PortDrawTrackLamps(const CameraView *view)
{
	if (s_lamps.empty())
		return;
	static Material material;
	static DrawCall call;
	Lamp::PrepareDrawing();
	material.m_shader = g_lampMaterial.m_shader;
	material.m_unk14 = g_lampMaterial.m_unk14;
	material.m_flags = g_lampMaterial.m_flags;
	material.m_texture = GetSpot();
	const Vector3 &right = *(const Vector3 *)view->m_worldMatrix.m[0], &up = *(const Vector3 *)view->m_worldMatrix.m[1], &front = *(const Vector3 *)view->m_worldMatrix.m[2], &eye = *(const Vector3 *)view->m_worldMatrix.m[3];
	std::vector<SpriteVertex> vertices;
	vertices.reserve(s_lamps.size() * 4);
	for (size_t i = 0; i < s_lamps.size(); i++)
	{
		const TrackLamp &lamp = s_lamps[i];
		if (!Shines(*lamp.m_object))
			continue;
		Vector3 place, direction;
		TransformPoint(place, lamp.m_place, lamp.m_object->m_body.m_matrix);
		Rotate(direction, lamp.m_direction, lamp.m_object->m_body.m_matrix);
		Vector3 way = eye - place;
		const float distance = way.Length();
		if (distance < 0.1f || way.Dot(front) >= -view->m_nearClipping)
			continue;
		way *= 1.0f / distance;
		const float facing = std::min(1.0f, way.Dot(direction) + 0.25f);		// the glass shines a little to the side too
		if (facing <= 0.0f)
			continue;
		const float shade = std::min(1.0f, facing * 2.0f), half = lamp.m_size * (0.8f + 1.2f * facing) + distance * 0.004f;
		const DWORD color = 0xFF000000 | (DWORD)(COLOR[0] * shade * 255.0f) << 16 | (DWORD)(COLOR[1] * shade * 255.0f) << 8 | (DWORD)(COLOR[2] * shade * 255.0f);
		place += way * (lamp.m_size * 0.5f);		// before the glass
		static const float corners[4][2] = { { -1.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, -1.0f }, { -1.0f, -1.0f } };
		for (int j = 0; j < 4; j++)
		{
			SpriteVertex vertex;
			vertex.m_position = place + right * (corners[j][0] * half) + up * (corners[j][1] * half);
			vertex.m_color = color;
			vertex.m_u = corners[j][0] * 0.5f + 0.5f;
			vertex.m_v = corners[j][1] * 0.5f + 0.5f;
			vertices.push_back(vertex);
		}
	}
	const int count = (int)vertices.size(), size = count * sizeof(SpriteVertex);
	if (!count)
		return;
	call.m_memory = 0;
	call.m_indices = 0;
	call.m_vertexSize = sizeof(SpriteVertex);
	call.m_format = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
	call.m_primitiveType = D3DPT_TRIANGLELIST;
	call.m_material = &material;
	call.m_numVertices = count;
	call.m_numPrimitives = count / 2;
	call.m_numIndices = count / 4 * 6;
	call.m_indexBuffer = g_renderDevice->GetQuadIndices();
	call.m_vertexBuffer = g_renderDevice->GetDynamicVertexBuffer(call.m_format, call.m_vertexSize);
	void *memory = call.m_vertexBuffer ? call.m_vertexBuffer->Lock(size) : NULL;
	if (!memory)
		return;
	memcpy(memory, &vertices[0], size);
	call.m_firstVertex = call.m_vertexBuffer->m_firstVertex;
	call.m_unk20 = 0;
	call.m_vertexBuffer->Unlock();
	g_renderDevice->ResetWorldMatrix();
	const int numPasses = g_renderDevice->BeginMaterial(&material);
	for (int pass = 0; pass < numPasses; pass++)
	{
		g_renderDevice->BeginPass(pass);
		g_renderDevice->Draw(&call, 0);
	}
	g_renderDevice->EndMaterial();
}
