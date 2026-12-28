// The world for the path tracer, see pathscene.h
#include "pathscene.h"
#include <map>
#include <string.h>
#include "Camera.h"
#include "DeviceTexture.h"
#include "LineBatch.h"
#include "Material.h"
#include "Model.h"
#include "TrackNodes.h"
#include "TrackObject.h"
#include "Tree.h"
#include "normals.h"

extern IDirect3DDevice9 *g_direct3DDevice;

namespace
{

// Bits of Material::m_flags, see Shader::SetStates
enum { MATERIAL_TWO_SIDES = 1, MATERIAL_CLAMPS = 0x3C, MATERIAL_ALPHA_TEST = 0x40 };
enum { SHADER_WATER = 25 };

// Of the track that the renderer has, one for each material
std::vector<const Texture *> s_textures;
const TrackObjects *s_track = NULL;

struct Collector : TrackVisitor
{
	PathMesh m_mesh;
	std::vector<int> m_numbers;			// of a vertex of all buffers in the mesh, and 1 more
	std::map<const Material *, int> m_materials;
	const Material *m_last;
	int m_material;

	Collector() : m_last(NULL), m_material(0) {}

	static bool HasLightMap(const Material *material) { return material->m_texture && material->m_unk4 && strstr(material->m_texture->m_name.c_str(), "lightmap"); }
	int AddMaterial(const Material *material)
	{
		const std::map<const Material *, int>::iterator found = m_materials.find(material);
		if (found != m_materials.end())
			return found->second;
		// The light is made anew, so the ground only has its second texture
		const bool hasLightMap = HasLightMap(material);
		s_textures.push_back(hasLightMap ? material->m_unk4 : material->m_texture);
		const int clamps = hasLightMap ? material->m_flags >> 4 : material->m_flags >> 2;
		PathMaterial added;
		added.m_flags = (material->m_flags & MATERIAL_TWO_SIDES ? PathMaterial::TWO_SIDES : 0) | (clamps & 1 ? PathMaterial::CLAMPED_U : 0) | (clamps & 2 ? PathMaterial::CLAMPED_V : 0);
		added.m_cut = material->m_flags & MATERIAL_ALPHA_TEST ? material->m_unk18 / 255.0f : -1.0f;
		if (material->m_unk14 && material->m_unk8C != SHADER_WATER)		// what is under the water is not seen yet
			added.m_flags |= PathMaterial::MIXED;
		m_mesh.m_materials.push_back(added);
		return m_materials[material] = (int)m_mesh.m_materials.size() - 1;
	}
	void Visit(const DrawCall &call, const char *vertices, int size, int first, const int *indices)
	{
		if (call.m_material != m_last)
		{
			m_last = call.m_material;
			m_material = AddMaterial(m_last);
		}
		const DWORD format = call.m_format;
		const int textureAt = 12 + (format & D3DFVF_NORMAL ? 12 : 0) + (format & D3DFVF_DIFFUSE ? 4 : 0) + (format & D3DFVF_SPECULAR ? 4 : 0) + (HasLightMap(m_last) ? 8 : 0);
		for (int i = 0; i < 3; i++)
		{
			const int number = first + indices[i];
			if (number >= (int)m_numbers.size())
				m_numbers.resize(number + 10000);
			if (!m_numbers[number])
			{
				PathVertex vertex;
				memcpy(vertex.m_place, vertices + indices[i] * size, sizeof(vertex.m_place));
				memcpy(vertex.m_uv, vertices + indices[i] * size + textureAt, sizeof(vertex.m_uv));
				m_mesh.m_vertices.push_back(vertex);
				m_numbers[number] = (int)m_mesh.m_vertices.size();
			}
			m_mesh.m_indices.push_back(m_numbers[number] - 1);
		}
		m_mesh.m_triangleMaterials.push_back((unsigned short)m_material);
	}
};

}

void PortTakeTrack(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers)
{
	if (!g_direct3DDevice->HasOwnWorld())
		return;
	s_textures.clear();
	s_track = objects;
	Collector collector;
	PortVisitTrack(objects, buffers, numBuffers, collector);
	PortVisitTrees(objects, buffers, numBuffers, collector);
	g_direct3DDevice->SetTrack(&collector.m_mesh);
}
void PortForgetTrack(const TrackObjects *objects)
{
	if (!objects || objects != s_track)
		return;
	s_textures.clear();
	s_track = NULL;
	if (g_direct3DDevice)
		g_direct3DDevice->SetTrack(NULL);
}

void PortTakeView(const CameraView *view)
{
	if (!g_direct3DDevice->HasOwnWorld())
		return;
	std::vector<IDirect3DBaseTexture9 *> textures(s_textures.size());
	for (size_t j = 0; j < textures.size(); j++)
		textures[j] = s_textures[j] ? ((const DeviceTexture *)s_textures[j])->m_texture : NULL;
	if (!textures.empty())
		g_direct3DDevice->SetTrackTextures(&textures[0], (int)textures.size());
	const ViewVolume &volume = view->m_volume;
	const Matrix &place = view->m_worldMatrix;
	PathView taken;
	for (int i = 0; i < 3; i++)
	{
		taken.m_place[i] = place.m[3][i];
		taken.m_corner[i] = place.m[2][i] + (place.m[0][i] * volume.m_left + place.m[1][i] * volume.m_top) / volume.m_near;
		taken.m_right[i] = place.m[0][i] * (volume.m_right - volume.m_left) / volume.m_near;
		taken.m_down[i] = place.m[1][i] * (volume.m_bottom - volume.m_top) / volume.m_near;
	}
	taken.m_near = volume.m_near;
	g_direct3DDevice->AddView(taken);
}
