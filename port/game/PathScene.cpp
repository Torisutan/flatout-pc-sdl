// The world for the path tracer, see pathscene.h
#include "pathscene.h"
#include "pointermap.h"
#include <map>
#include <set>
#include <math.h>
#include <string.h>
#include "Camera.h"
#include "Car.h"
#include "DeviceBuffers.h"
#include "DeviceTexture.h"
#include "LineBatch.h"
#include "Material.h"
#include "Model.h"
#include "Plant.h"
#include "Shader.h"
#include "SkidMarks.h"
#include "TrackNodes.h"
#include "TrackObject.h"
#include "Tree.h"
#include "VectorTools.h"
#include "daylight.h"
#include "dirt.h"
#include "normals.h"
#include "options.h"
#include "pieces.h"
#include "shadows.h"
#include "weather.h"
#include "Race.h"
#include "SkyDome.h"

extern IDirect3DDevice9 *g_direct3DDevice;

namespace
{

// Bits of Material::m_flags, see Shader::SetStates
enum { MATERIAL_TWO_SIDES = 1, MATERIAL_CLAMPS = 0x3C, MATERIAL_ALPHA_TEST = 0x40 };
enum { SHADER_CAR_PAINT = 5, SHADER_CAR_WINDOW = 6, SHADER_WATER = 25 };
enum { NODE_OBJECT = 1, NODE_TRACK_MODEL = 6 };		// SceneNode::m_unk4

// Of the track that the renderer has, one for each material
std::vector<const Texture *> s_textures;
const TrackObjects *s_track = NULL;
const Texture *s_lightMap = NULL;		// until the renderer has it

bool HasLightMap(const Material *material) { return material->m_texture && material->m_unk4 && strstr(material->m_texture->m_name.c_str(), "lightmap"); }
// The light is made anew, so the ground only has its second texture
const Texture *GetTexture(const Material *material) { return HasLightMap(material) ? material->m_unk4 : material->m_texture; }
PathMaterial GetMaterial(const Material *material)
{
	const int clamps = HasLightMap(material) ? material->m_flags >> 4 : material->m_flags >> 2;
	PathMaterial made;
	made.m_flags = (material->m_flags & MATERIAL_TWO_SIDES ? PathMaterial::TWO_SIDES : 0) | (clamps & 1 ? PathMaterial::CLAMPED_U : 0) | (clamps & 2 ? PathMaterial::CLAMPED_V : 0);
	made.m_cut = material->m_flags & MATERIAL_ALPHA_TEST ? material->m_unk18 / 255.0f : -1.0f;
	if (material->m_unk14)
		made.m_flags |= PathMaterial::MIXED;
	if (material->m_unk8C == SHADER_WATER)
		made.m_flags |= PathMaterial::MIXED | PathMaterial::WATER;
	if (HasLightMap(material))
		made.m_flags |= PathMaterial::GROUND;
	if (material->m_unk8C == SHADER_CAR_PAINT)
		made.m_flags |= PathMaterial::PAINT;
	if (material->m_unk8C == SHADER_CAR_WINDOW && !(material->m_texture && strstr(material->m_texture->m_name.c_str(), "_damaged")))		// Car::BreakWindow only leaves the edges
		made.m_flags |= PathMaterial::MIXED | PathMaterial::GLASS;
	if (material->m_texture && strstr(material->m_texture->m_name.c_str(), "alpha_windows"))		// of the wreck in the menu
		made.m_flags |= PathMaterial::MIXED | PathMaterial::GLASS;
	if (material->m_texture && strstr(material->m_texture->m_name.c_str(), "wirefence"))
		made.m_flags |= PathMaterial::WIRES;
	if (material->m_unk8 && strstr(material->m_unk8->m_name.c_str(), "lights_glowlit"))		// Car::UpdateLights
		made.m_flags |= PathMaterial::SHINES;
	return made;
}
unsigned int GetColor(const char *vertex, DWORD format)
{
	unsigned int color = 0xFFFFFFFF;
	if (format & D3DFVF_DIFFUSE)
		memcpy(&color, vertex + 12 + (format & D3DFVF_NORMAL ? 12 : 0), sizeof(color));
	return color;
}
// On an octahedron that is folded into a square, 16 bits for each side
unsigned int PackNormal(const Vector3 &normal)
{
	const float size = fabsf(normal.x) + fabsf(normal.y) + fabsf(normal.z);
	if (!(size > 1.0e-6f))
		return 0;
	float x = normal.x / size, y = normal.y / size;
	if (normal.z < 0.0f)
	{
		const float folded = (1.0f - fabsf(y)) * (x < 0.0f ? -1.0f : 1.0f);
		y = (1.0f - fabsf(x)) * (y < 0.0f ? -1.0f : 1.0f);
		x = folded;
	}
	const unsigned int packed = (unsigned int)((x * 0.5f + 0.5f) * 65535.0f + 0.5f) | (unsigned int)((y * 0.5f + 0.5f) * 65535.0f + 0.5f) << 16;
	return packed ? packed : 1;
}
Vector3 UnpackNormal(unsigned int packed)
{
	float x = (packed & 65535) / 32767.5f - 1.0f, y = (packed >> 16) / 32767.5f - 1.0f;
	const float z = 1.0f - fabsf(x) - fabsf(y);
	if (z < 0.0f)
	{
		const float folded = (1.0f - fabsf(y)) * (x < 0.0f ? -1.0f : 1.0f);
		y = (1.0f - fabsf(x)) * (y < 0.0f ? -1.0f : 1.0f);
		x = folded;
	}
	return Vector3(x, y, z);		// not of length 1
}
unsigned int GetNormal(const char *vertex, DWORD format)
{
	Vector3 normal(0.0f, 0.0f, 0.0f);
	if (format & D3DFVF_NORMAL)
		memcpy(&normal, vertex + 12, sizeof(normal));
	return PackNormal(normal);
}
int GetTexturePlace(DWORD format) { return 12 + (format & D3DFVF_NORMAL ? 12 : 0) + (format & D3DFVF_DIFFUSE ? 4 : 0) + (format & D3DFVF_SPECULAR ? 4 : 0); }

unsigned int GetLightPlace(const char *coordinates)
{
	float at[2];
	unsigned int packed = 0;
	memcpy(at, coordinates, sizeof(at));
	for (int i = 0; i < 2; i++)
		packed |= (unsigned int)((at[i] < 0.0f ? 0.0f : at[i] > 1.0f ? 1.0f : at[i]) * 65535.0f + 0.5f) << i * 16;
	return packed;
}

struct Collector : TrackVisitor
{
	PathMesh m_mesh;
	std::vector<int> m_numbers;			// of a vertex of all buffers in the mesh, and 1 more
	std::map<const Material *, int> m_materials;
	const Material *m_last;
	int m_material;

	Collector() : m_last(NULL), m_material(0) {}

	int AddMaterial(const Material *material)
	{
		const std::map<const Material *, int>::iterator found = m_materials.find(material);
		if (found != m_materials.end())
			return found->second;
		s_textures.push_back(GetTexture(material));
		if (HasLightMap(material))
			s_lightMap = material->m_texture;
		m_mesh.m_materials.push_back(GetMaterial(material));
		return m_materials[material] = (int)m_mesh.m_materials.size() - 1;
	}
	void Visit(const DrawCall &call, const char *vertices, int size, int first, const int *indices)
	{
		if (call.m_material != m_last)
		{
			m_last = call.m_material;
			m_material = AddMaterial(m_last);
		}
		const int textureAt = GetTexturePlace(call.m_format) + (HasLightMap(m_last) ? 8 : 0);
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
				vertex.m_normal = 0;
				vertex.m_color = HasLightMap(m_last) ? GetLightPlace(vertices + indices[i] * size + textureAt - 8) : GetColor(vertices + indices[i] * size, call.m_format);
				m_mesh.m_vertices.push_back(vertex);
				m_numbers[number] = (int)m_mesh.m_vertices.size();
			}
			m_mesh.m_indices.push_back(m_numbers[number] - 1);
		}
		m_mesh.m_triangleMaterials.push_back((unsigned short)m_material);
	}
	void AddNormals()
	{
		if (m_mesh.m_indices.empty())
			return;
		std::vector<Vector3> normals;
		PortMakeNormals(&m_mesh.m_vertices[0], sizeof(PathVertex), (int)m_mesh.m_vertices.size(), &m_mesh.m_indices[0], m_mesh.m_indices.size(), normals);
		for (size_t i = 0; i < normals.size(); i++)
			m_mesh.m_vertices[i].m_normal = PackNormal(normals[i]);
	}
	// scale: of the tree
	void AddPicture(const TreePicture &picture, const Vector3 &place, const Vector3 &scale, const Material *material)
	{
		PathPicture added;
		added.m_place[0] = place.x;
		added.m_place[1] = place.y;
		added.m_place[2] = place.z;
		added.m_halfWidth = picture.m_halfWidth * scale.x;
		added.m_halfHeight = picture.m_halfHeight * scale.y;
		for (int i = 0; i < 4; i++)
			added.m_uv[i] = g_treeCoordinates[picture.m_corners >> i * 8 & 31];
		added.m_material = AddMaterial(material);
		m_mesh.m_pictures.push_back(added);
	}
	// As Tree::Draw does close to the camera, whatever the distance
	void AddLeaves(const TrackObjects *objects)
	{
		for (int i = 0; i < objects->m_numTrees; i++)
		{
			const Tree &tree = objects->m_trees[i];
			const TreePicture *pictures = tree.m_leaves ? (const TreePicture *)tree.m_leaves->m_memory : NULL;
			for (int j = 0; pictures && j < tree.m_leaves->m_numPrimitives; j++)
			{
				Vector3 place;
				TransformPoint(place, pictures[j].m_position, tree.m_matrix);
				AddPicture(pictures[j], place, tree.m_scale, tree.m_leaves->m_material);
			}
			if (!pictures && !tree.m_branches && !tree.m_trunk && tree.m_far && objects->m_farTreeMaterials[tree.m_kind])
				AddPicture(*tree.m_far, tree.m_far->m_position, Vector3(1.0f, 1.0f, 1.0f), objects->m_farTreeMaterials[tree.m_kind]);
		}
	}
	// As SceneRenderer::DrawPlants, but without wind
	void AddPlants(const PlantSettings &settings, int numPlants)
	{
		const int material = AddMaterial(&settings.m_material);
		m_mesh.m_materials[material].m_flags |= PathMaterial::LEAVES;
		for (int i = 0; i < numPlants; i++)
		{
			const Plant &plant = settings.m_plants[i];
			const int kind = plant.m_bits >> 2 & 3, column = plant.m_bits & 3, place = plant.m_place & 0xFFFFFF;
			const float size = plant.m_size / 255.0f, angle = plant.m_angle * (6.2831855f / 256.0f);
			const float width = settings.m_minSizes[kind].x + (settings.m_maxSizes[kind].x - settings.m_minSizes[kind].x) * size;
			const float height = settings.m_minSizes[kind].y + (settings.m_maxSizes[kind].y - settings.m_minSizes[kind].y) * size;
			const float x = settings.m_x.m_min + (settings.m_x.m_max - settings.m_x.m_min) * (place & 4095) / 4095.0f, z = settings.m_z.m_min + (settings.m_z.m_max - settings.m_z.m_min) * (place >> 12) / 4095.0f;
			const float y = settings.m_y.m_min + (settings.m_y.m_max - settings.m_y.m_min) * plant.m_y / 65535.0f;
			const unsigned int first = (unsigned int)m_mesh.m_vertices.size();
			for (int j = 0; j < 4; j++)
			{
				const float side = j == 0 || j == 3 ? 1.0f : -1.0f;
				const bool isTop = j > 1;
				const PathVertex vertex = { { x + cosf(angle) * width * side, y + (isTop ? height : 0.0f), z + sinf(angle) * width * side }, { (column + (side > 0.0f ? 1 : 0)) * 0.25f, (kind + (isTop ? 0 : 1)) * 0.25f }, 0, plant.m_color };
				m_mesh.m_vertices.push_back(vertex);
			}
			static const int corners[6] = { 0, 1, 2, 0, 2, 3 };
			for (int k = 0; k < 6; k++)
				m_mesh.m_indices.push_back(first + corners[k]);
			m_mesh.m_triangleMaterials.insert(m_mesh.m_triangleMaterials.end(), 2, (unsigned short)material);
		}
	}
};
Collector *s_collector = NULL;		// between PortTakeTrack and PortTakePlants

// Those that the renderer has. Never destroyed, as models may go after it when the game ends
struct KnownModel
{
	KnownModel() : m_number(0), m_numParts(0) {}

	int m_number;
	size_t m_numParts;
	PathMesh m_shape;				// only of those with bones, before they are bent
	std::vector<float> m_bones;		// with which the renderer has it
};
typedef PointerMap<Model, KnownModel> KnownModels;
KnownModels &GetKnownModels()
{
	static KnownModels *models = new KnownModels;
	return *models;
}

// Until the renderer gets them. Some may be gone by then, so they are only compared
std::set<const DrawCall *> s_changedShapes;

// The vertices of a part are either in a buffer, or in memory where the game changes them
void AddPart(PathMesh &mesh, const DrawCall &call, int material)
{
	const bool isStrip = call.m_primitiveType == D3DPT_TRIANGLESTRIP;
	if ((!isStrip && call.m_primitiveType != D3DPT_TRIANGLELIST) || (!call.m_memory && !call.m_vertexBuffer) || (call.m_numIndices && !call.m_indices && !call.m_indexBuffer))
		return;
	const int size = call.m_vertexSize, lowest = call.m_numIndices ? call.m_unk20 : 0, numVertices = call.m_numVertices, textureAt = GetTexturePlace(call.m_format);
	const char *vertices = call.m_memory ? call.m_memory : (const char *)call.m_vertexBuffer->Lock(0, 0, D3DLOCK_READONLY);
	const unsigned short *indices = !call.m_numIndices ? NULL : call.m_indexBuffer ? (const unsigned short *)call.m_indexBuffer->Lock(0, 0, D3DLOCK_READONLY) : call.m_indices;
	const char *from = !vertices || call.m_memory ? vertices : vertices + (call.m_firstVertex + lowest) * size;
	const unsigned short *numbers = indices && call.m_indexBuffer ? indices + call.m_firstIndex : indices;
	const unsigned int first = (unsigned int)mesh.m_vertices.size();
	int i;
	if (from && (numbers || !call.m_numIndices))
	{
		for (i = 0; i < numVertices; i++)
		{
			PathVertex vertex = {};
			memcpy(vertex.m_place, from + i * size, sizeof(vertex.m_place));
			if (call.m_format & D3DFVF_TEXCOUNT_MASK)
				memcpy(vertex.m_uv, from + i * size + textureAt, sizeof(vertex.m_uv));
			vertex.m_normal = GetNormal(from + i * size, call.m_format);
			vertex.m_color = GetColor(from + i * size, call.m_format);
			mesh.m_vertices.push_back(vertex);
		}
		for (i = 0; i < call.m_numPrimitives; i++)
		{
			const int start = isStrip ? i : i * 3;
			int corners[3];
			bool isInside = true;
			for (int j = 0; j < 3; j++)
			{
				const int index = start + (isStrip && (i & 1) && j ? 3 - j : j);
				corners[j] = numbers ? numbers[index] - lowest : index;
				isInside = isInside && corners[j] >= 0 && corners[j] < numVertices;
			}
			if (!isInside)
				continue;
			for (int k = 0; k < 3; k++)
				mesh.m_indices.push_back(first + corners[k]);
			mesh.m_triangleMaterials.push_back((unsigned short)material);
		}
	}
	if (vertices && !call.m_memory)
		call.m_vertexBuffer->Unlock();
	if (indices && call.m_indexBuffer)
		call.m_indexBuffer->Unlock();
}

void MakeMesh(PathMesh &mesh, const Model *model)
{
	for (size_t i = 0; i < model->m_parts.GetCount(); i++)
	{
		const DrawCall *part = model->m_parts.m_begin[i];
		AddPart(mesh, *part, (int)i);
		mesh.m_materials.push_back(GetMaterial(part->m_material));
		s_changedShapes.erase(part);
	}
}

// As pro_skin.sha: the bytes of the colour are a bone and its weight, twice. The matrices lead into the world
void Bend(PathMesh &mesh, const BoneMatrices &bones)
{
	for (size_t i = 0; i < mesh.m_vertices.size(); i++)
	{
		PathVertex &vertex = mesh.m_vertices[i];
		const Vector3 from(vertex.m_place[0], vertex.m_place[1], vertex.m_place[2]);
		const unsigned int bits = vertex.m_color;
		const Vector3 along = UnpackNormal(vertex.m_normal);
		float place[3] = { 0.0f, 0.0f, 0.0f };
		Vector3 normal(0.0f, 0.0f, 0.0f);
		for (int j = 0; j < 2; j++)
		{
			const unsigned int bone = bits >> j * 16 & 255;
			if (bone >= (unsigned int)bones.m_count)
				continue;
			Vector3 to;
			const Matrix &matrix = bones.m_matrices[bone];
			TransformPoint(to, from, matrix);
			const float weight = (bits >> (j * 16 + 8) & 255) / 255.0f;
			for (int k = 0; k < 3; k++)
				(&normal.x)[k] += (along.x * matrix.m[0][k] + along.y * matrix.m[1][k] + along.z * matrix.m[2][k]) * weight;
			place[0] += to.x * weight;
			place[1] += to.y * weight;
			place[2] += to.z * weight;
		}
		memcpy(vertex.m_place, place, sizeof(vertex.m_place));
		vertex.m_normal = vertex.m_normal ? PackNormal(normal) : 0;
		vertex.m_color = 0xFFFFFFFF;
	}
	mesh.m_isBent = true;
}

// A driver or a wiper. The game gives each one a model of its own
int GetBentModelNumber(const Model *model, const BoneMatrices &bones)
{
	KnownModel &known = GetKnownModels()[model];
	// Vertices without bones, kept as reading them back from a buffer each time is slow
	if (known.m_shape.m_vertices.empty())
	{
		MakeMesh(known.m_shape, model);
		if (known.m_number)
			g_direct3DDevice->RemoveModel(known.m_number);
		known.m_number = 0;
		known.m_bones.clear();
	}
	const size_t numFloats = bones.m_count * 16;
	const float *floats = &bones.m_matrices[0].m[0][0];
	if (known.m_number && known.m_bones.size() == numFloats && IsStill(floats, &known.m_bones[0], numFloats))
		return known.m_number;
	known.m_bones.assign(floats, floats + numFloats);
	PathMesh mesh = known.m_shape;
	Bend(mesh, bones);
	if (known.m_number)
		g_direct3DDevice->ChangeModel(known.m_number, &mesh);
	else
		known.m_number = g_direct3DDevice->AddModel(&mesh);
	return known.m_number;
}

int GetModelNumber(const Model *model)
{
	const size_t numParts = model->m_parts.GetCount();
	const KnownModel *found = GetKnownModels().Find(model);
	if (found)
	{
		if (found->m_numParts == numParts)
		{
			bool hasChanged = false;
			for (size_t i = 0; i < numParts && !s_changedShapes.empty() && !hasChanged; i++)
				hasChanged = s_changedShapes.count(model->m_parts.m_begin[i]) != 0;
			if (hasChanged)
			{
				PathMesh changed;
				MakeMesh(changed, model);
				g_direct3DDevice->ChangeModel(found->m_number, &changed);
			}
			return found->m_number;
		}
		PortForgetModel(model);
	}
	PathMesh mesh;
	MakeMesh(mesh, model);
	KnownModel added;
	added.m_number = g_direct3DDevice->AddModel(&mesh);
	added.m_numParts = numParts;
	GetKnownModels()[model] = added;
	return added.m_number;
}

void TakeNode(const SceneNode *node, Car *const *insideCars, int numViews)
{
	const LodSet *lods;
	const Matrix *place;
	const BoneMatrices *bones = NULL;
	PathThing thing;
	thing.m_object = node;
	thing.m_hiddenFrom = 0;
	if (node->m_unk4 == NODE_TRACK_MODEL)
	{
		lods = &((const TrackModel *)node)->m_lods;
		place = ((const TrackModel *)node)->m_matrix;
	}
	else if (node->m_unk4 == NODE_OBJECT)
	{
		const ObjectNode *object = (const ObjectNode *)node;
		if (object->m_flags & 2)		// not shown
			return;
		if (object->m_bones.m_matrices && object->m_bones.m_count > 0)
			bones = &object->m_bones;
		lods = &object->m_lods;
		place = &object->m_worldMatrix;
		const Dummy *root = object;
		while (root->m_parent)
			root = root->m_parent;
		for (int i = 0; i < numViews; i++)
			thing.m_hiddenFrom |= insideCars[i] && insideCars[i]->m_rootNode == root ? 1 << i : 0;
	}
	else
		return;
	const Model *model = lods->m_numLods ? lods->m_lods[lods->m_fixedLod != -1 ? lods->m_fixedLod : 0].m_model : NULL;		// the best one: a mirror may be closer than the camera
	if (!model || !place || !model->m_parts.GetCount())
		return;
	thing.m_model = bones ? GetBentModelNumber(model, *bones) : GetModelNumber(model);
	for (int row = 0; row < 4; row++)
	{
		for (int column = 0; column < 3; column++)
			thing.m_place[row][column] = !bones ? place->m[row][column] : row == column ? 1.0f : 0.0f;
	}
	const size_t numParts = model->m_parts.GetCount();
	static std::vector<PathMaterial> materials;
	static std::vector<IDirect3DBaseTexture9 *> textures, damagedTextures;
	materials.resize(numParts);
	textures.resize(numParts);
	damagedTextures.resize(numParts);
	DirtValues dirt;
	thing.m_dirt = NULL;
	for (size_t j = 0; j < numParts; j++)
	{
		const Material *material = model->m_parts.m_begin[j]->m_material;
		const Texture *texture = GetTexture(material);
		if (!thing.m_dirt && PortGetDirt(material, place, dirt))		// all its parts belong to the same car
			thing.m_dirt = dirt;
		materials[j] = GetMaterial(material);
		textures[j] = texture ? ((const DeviceTexture *)texture)->m_texture : NULL;
		damagedTextures[j] = material->m_unk8C == SHADER_CAR_PAINT && material->m_unk8 ? ((const DeviceTexture *)material->m_unk8)->m_texture : NULL;
	}
	thing.m_materials = &materials[0];
	thing.m_textures = &textures[0];
	thing.m_damagedTextures = &damagedTextures[0];
	g_direct3DDevice->AddThing(thing);
}

// Triangles that are made anew for each picture, all in one model
struct LooseMesh
{
	LooseMesh() : m_number(0) {}

	int m_number;
	std::vector<PathVertex> m_vertices;		// as the renderer has them
	std::vector<unsigned int> m_indices;

	void Take(std::vector<PathVertex> &vertices, std::vector<unsigned int> &indices, unsigned int flags, const Texture *texture, unsigned int hiddenFrom)
	{
		if (indices.empty() && !m_number)
			return;
		const bool isSame = m_number && m_indices == indices && m_vertices.size() == vertices.size() && (vertices.empty() || !memcmp(&m_vertices[0], &vertices[0], vertices.size() * sizeof(vertices[0])));
		PathMaterial material;
		material.m_flags = flags;
		material.m_cut = -1.0f;
		if (!isSame)
		{
			m_vertices = vertices;
			m_indices = indices;
			PathMesh mesh;
			mesh.m_vertices.swap(vertices);		// nobody needs them afterwards
			mesh.m_indices.swap(indices);
			mesh.m_triangleMaterials.resize(m_indices.size() / 3, 0);
			mesh.m_materials.push_back(material);
			mesh.m_isBent = true;
			if (m_number)
				g_direct3DDevice->ChangeModel(m_number, &mesh);
			else
				m_number = g_direct3DDevice->AddModel(&mesh);
		}
		if (m_indices.empty())
			return;
		IDirect3DBaseTexture9 *data = texture ? ((const DeviceTexture *)texture)->m_texture : NULL, *damaged = NULL;
		PathThing thing;
		memset(&thing, 0, sizeof(thing));
		thing.m_object = this;
		thing.m_model = m_number;
		for (int i = 0; i < 3; i++)
			thing.m_place[i][i] = 1.0f;
		thing.m_hiddenFrom = hiddenFrom;
		thing.m_materials = &material;
		thing.m_textures = &data;
		thing.m_damagedTextures = &damaged;
		g_direct3DDevice->AddThing(thing);
	}
};

void TakePieces()
{
	static LooseMesh meshes[2];
	std::vector<PathVertex> vertices[2];
	PortTakePieces(vertices[0], vertices[1]);
	for (int i = 0; i < 2; i++)
	{
		std::vector<unsigned int> indices(vertices[i].size());
		for (size_t j = 0; j < indices.size(); j++)
			indices[j] = (unsigned int)j;
		meshes[i].Take(vertices[i], indices, PathMaterial::TWO_SIDES | PathMaterial::COLORED | (i ? PathMaterial::GLASS | PathMaterial::MIXED : PathMaterial::PAINT), NULL, 0);
	}
}

// The strips of all wheels
void TakeSkidMarks()
{
	static LooseMesh mesh;
	std::vector<PathVertex> vertices;
	std::vector<unsigned int> indices;
	for (const ListNode<SkidMarks *> *node = g_skidMarks.m_count ? g_skidMarks.m_next : &g_skidMarks; node != &g_skidMarks; node = node->m_next)
	{
		const SkidMarks &marks = *node->m_item;
		for (int i = marks.m_firstSegment; ; i = (i + 1) & (MAX_SKID_SEGMENTS - 1))
		{
			const SkidSegment &segment = marks.m_segments[i];
			const unsigned int first = (unsigned int)vertices.size();
			for (int j = 0; j < segment.m_numVertices; j++)
			{
				const SkidVertex &from = marks.m_vertices[segment.m_firstVertex + j];
				PathVertex vertex;
				memcpy(vertex.m_place, &from.m_position, sizeof(vertex.m_place));
				vertex.m_uv[0] = from.m_u;
				vertex.m_uv[1] = from.m_v;
				vertex.m_normal = 0;
				vertex.m_color = from.m_color.m_value;
				vertices.push_back(vertex);
				for (int k = 0; k < 3 && j > 1; k++)
					indices.push_back(first + j - 2 + k);
			}
			if (i == marks.m_lastSegment)
				break;
		}
	}
	mesh.Take(vertices, indices, PathMaterial::TWO_SIDES | PathMaterial::MIXED | PathMaterial::MARK, g_scene->m_unkDE0.m_texture, PathThing::ONLY_CAMERAS);
}

}

void PortTakeTrack(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers)
{
	if (!g_direct3DDevice->HasOwnWorld())
		return;
	s_textures.clear();
	s_lightMap = NULL;
	s_track = objects;
	delete s_collector;
	s_collector = new Collector;
	PortVisitTrack(objects, buffers, numBuffers, *s_collector);
	PortVisitTrees(objects, buffers, numBuffers, *s_collector);
	s_collector->AddNormals();
	s_collector->AddLeaves(objects);
}
void PortTakePlants(const PlantSettings &settings, int numPlants)
{
	if (!s_collector)
		return;
	s_collector->AddPlants(settings, numPlants);
	g_direct3DDevice->SetTrack(&s_collector->m_mesh);
	delete s_collector;
	s_collector = NULL;
}
void PortForgetTrack(const TrackObjects *objects)
{
	if (!objects || objects != s_track)
		return;
	s_textures.clear();
	s_lightMap = NULL;
	s_track = NULL;
	delete s_collector;
	s_collector = NULL;
	if (g_direct3DDevice)
		g_direct3DDevice->SetTrack(NULL);
}

void PortForgetModel(const Model *model)
{
	const KnownModel *found = GetKnownModels().Find(model);
	if (!found)
		return;
	if (g_direct3DDevice)
		g_direct3DDevice->RemoveModel(found->m_number);
	GetKnownModels().erase(model);
}
void PortChangeShape(const DrawCall *shape)
{
	if (g_direct3DDevice && g_direct3DDevice->HasOwnWorld())
		s_changedShapes.insert(shape);
}
void PortTakeThings(const ActiveNodes *nodes, Car *const *insideCars, CameraView *const *views, int numViews)
{
	if (!g_direct3DDevice->HasOwnWorld())
		return;
	int i;
	PortFindLamps();
	std::vector<PathLamp> lamps;
	PortTakeAllLamps(lamps);
	g_direct3DDevice->SetLamps(lamps.empty() ? NULL : &lamps[0], (int)lamps.size());
	std::vector<PathGlow> glows;
	PortTakeGlows(glows, views, insideCars, numViews);
	g_direct3DDevice->SetGlows(glows.empty() ? NULL : &glows[0], (int)glows.size());
	// Other rays than those of its camera find a car whose driver looks out of it
	for (i = 0; i < numViews; i++)
	{
		if (insideCars[i])
			insideCars[i]->SetViewMode(1);
	}
	TakePieces();
	TakeSkidMarks();
	PortFindDirtyCars();
	const NodeList &list = nodes->m_list;
	for (i = 0; list.m_leaves && i < list.m_unk28 * list.m_unk28; i++)
	{
		for (const NodePlace *place = (const NodePlace *)(list.m_leaves[i].m_nodes & ~(uintptr_t)3); place; place = place->m_next)
		{
			if (place->m_next)
				__builtin_prefetch(place->m_next->m_node);
			TakeNode(place->m_node, insideCars, numViews);
		}
	}
	if (insideCars[numViews - 1])		// as SceneRenderer::FindVisible has left it
		insideCars[numViews - 1]->SetViewMode(2);
}

// The painted colour of the ground is that of the shade, and the sky of the track had a colour too: both have to go
static void TakeGround()
{
	if (!s_lightMap || !((const DeviceTexture *)s_lightMap)->m_texture)
		return;
	static float sun[SUN_MAP_SIZE * SUN_MAP_SIZE][4];
	float middle[3];
	PathGround ground;
	ground.m_lightMap = ((const DeviceTexture *)s_lightMap)->m_texture;
	ground.m_sun = sun;
	PortMeasureSun((IDirect3DTexture9 *)ground.m_lightMap, sun, middle);
	for (int i = 0; i < 3; i++)
		ground.m_sky[i] = ((&g_scene->m_ambientColor.x)[i] + (&g_scene->m_ambientBlack.x)[i]) * 0.5f;
	if (PortGetDaylight())		// the painted light stays that of the day, only the sky and the sun are others
		PortGetPaintedSky(ground.m_sky);
	g_direct3DDevice->SetGround(ground);
	s_lightMap = NULL;
}

static void TakeSky(int time)
{
	const float SUN_IN_RAIN = 0.1f;		// less than PortGetSunInRain, as here the clouds light all things by themselves
	const SkyDome &dome = *g_scene->m_sky.m_sky;
	PathSky sky = {};
	int i;
	for (i = 0; i < 3; i++)
	{
		sky.m_toSun[i] = -g_scene->m_lightMatrix.m[2][i];
		sky.m_sunColor[i] = (&g_scene->m_sunColor.x)[i];
	}
	sky.m_sunIntensity = g_scene->m_sunIntensity;
	sky.m_domeAmbient = 1.0f;
	for (i = 0; i < PathSky::GRADIENT_SIZE; i++)
	{
		Vector3 color(g_scene->m_ambientColor.x, g_scene->m_ambientColor.y, g_scene->m_ambientColor.z);		// some tracks have no sky
		if (dome.m_parts & SKY_DOME)
		{
			const float at = i * (dome.m_gradientSize - 1) / (PathSky::GRADIENT_SIZE - 1.0f);
			const int first = (int)at, second = first + 1 < dome.m_gradientSize ? first + 1 : first;
			color = dome.m_gradient[first] * (first + 1 - at) + dome.m_gradient[second] * (at - first);
		}
		sky.m_gradient[i][0] = color.x;
		sky.m_gradient[i][1] = color.y;
		sky.m_gradient[i][2] = color.z;
	}
	if (dome.m_parts & SKY_DOME)
		sky.m_domeAmbient = dome.m_domeAmbient;
	if (dome.m_parts & SKY_CLOUDS)
	{
		sky.m_cloudAltitude = dome.m_cloudAltitude;
		sky.m_cloudVolume = dome.m_cloudVolume;
		sky.m_cloudSlope = dome.m_cloudCurvature / dome.m_cloudSize;
		sky.m_cloudSize = dome.m_cloudSize;
		sky.m_cloudTiling = dome.m_cloudTiling;
		sky.m_cloudAmbient = dome.m_cloudAmbient;
		sky.m_cloudWind = fmodf(time * (0.001f / 160.0f), 1.0f);		// as SkyDome::ScrollClouds
		for (i = 0; i < 2; i++)
			sky.m_textures[i] = dome.m_unk1990[i].m_texture ? ((const DeviceTexture *)dome.m_unk1990[i].m_texture)->m_texture : NULL;
	}
	if (dome.m_parts & SKY_HORIZON)
	{
		const SpriteVertex *vertices = (const SpriteVertex *)dome.m_unk1AD8.m_vertexBuffer->Lock(0, 0, D3DLOCK_READONLY);
		if (vertices)		// one at the top, then one at the bottom
		{
			sky.m_horizonRadius = vertices[0].m_position.x;
			sky.m_horizonBottom = vertices[1].m_position.y;
			sky.m_horizonHeight = vertices[0].m_position.y - vertices[1].m_position.y;
			dome.m_unk1AD8.m_vertexBuffer->Unlock();
		}
		sky.m_textures[2] = dome.m_unk1B10.m_texture ? ((const DeviceTexture *)dome.m_unk1B10.m_texture)->m_texture : NULL;
	}
	sky.m_haze = GetPortOption(OPTION_AIR) > 0.0f ? 1.0f : 0.0f;
	float weather[4];
	PortGetWeather(weather);
	PortGetPuddles(sky.m_puddles);
	if (weather[3] == WEATHER_RAIN)
	{
		sky.m_rain = 1.0f + (float)fmod(time * 0.001 + 100.0, 1000.0);		// the race begins at -3 seconds, and 0 would be no rain
		sky.m_sunIntensity *= SUN_IN_RAIN;
		const float grey = sky.m_sunColor[0] * 0.299f + sky.m_sunColor[1] * 0.587f + sky.m_sunColor[2] * 0.114f;
		for (i = 0; i < 3; i++)
			sky.m_sunColor[i] = grey * 0.8f + sky.m_sunColor[i] * 0.2f;
	}
	for (i = 0; i < 2; i++)		// as pro_water.sha
	{
		const Vector4 &waves = g_waterConstants[i];
		sky.m_waves[i][0] = waves.x;
		sky.m_waves[i][1] = waves.y;
		sky.m_waves[i][2] = (float)fmod(time * 0.001 * waves.z, 1.0);
		sky.m_waves[i][3] = (float)fmod(time * 0.001 * waves.w, 1.0);
	}
	for (i = 0; i < 3; i++)
		sky.m_waterColor[i] = (&g_scene->m_waterColorMin.x)[i];
	g_direct3DDevice->SetSky(sky);
}

void PortTakeView(const CameraView *view, int time)
{
	if (!g_direct3DDevice->HasOwnWorld())
		return;
	std::vector<IDirect3DBaseTexture9 *> textures(s_textures.size());
	for (size_t j = 0; j < textures.size(); j++)
		textures[j] = s_textures[j] ? ((const DeviceTexture *)s_textures[j])->m_texture : NULL;
	if (!textures.empty())
		g_direct3DDevice->SetTrackTextures(&textures[0], (int)textures.size());
	TakeGround();
	TakeSky(time);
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
