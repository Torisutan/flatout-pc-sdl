#include "PathWorld.h"
#include "materials.h"
#include "options.h"
#ifdef __SSE2__
#include <emmintrin.h>
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace
{
const uint32_t MAP_NORMALS = 64;				// in the flags beside those of PathMaterial, then 128 for roughness. 256 and 512 are PathMaterial::PAINT and GLASS
const uint32_t RELIEF = 32768;				// in the same flags, this many times a SurfaceRelief
const VkDeviceSize WORK_ALIGNMENT = 256;		// no card may ask for more

// In path.glsl it is Thing
struct ThingValues
{
	float m_place[4][3];
	VkDeviceAddress m_vertices, m_indices, m_triangleMaterials;
	uint32_t m_firstOpen, m_firstMaterial;
	float m_placeBefore[4][3];			// in the last picture
	VkDeviceAddress m_verticesBefore;	// or 0 when they are the same
	float m_dirt[3][4];					// as in dirt.h
};

const float WHITE = 1.3f;		// for the curve of the film

uint32_t GetSlot(IDirect3DBaseTexture9 *texture) { return texture && texture->GetType() == D3DRTYPE_TEXTURE ? static_cast<PathTexture *>(texture)->m_slot : 0; }

void Wait(VkCommandBuffer commands, VkPipelineStageFlags2 fromStage, VkAccessFlags2 fromAccess, VkPipelineStageFlags2 toStage, VkAccessFlags2 toAccess)
{
	VkMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
	barrier.srcStageMask = fromStage;
	barrier.srcAccessMask = fromAccess;
	barrier.dstStageMask = toStage;
	barrier.dstAccessMask = toAccess;
	VkDependencyInfo info = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	info.memoryBarrierCount = 1;
	info.pMemoryBarriers = &barrier;
	vk.CmdPipelineBarrier2(commands, &info);
}

void CopyRoom(VkCommandBuffer commands, const Room &room, VkDeviceSize size, Buffer &to)
{
	VkBufferCopy2 region = { VK_STRUCTURE_TYPE_BUFFER_COPY_2 };
	region.srcOffset = room.m_offset;
	region.size = size;
	VkCopyBufferInfo2 copy = { VK_STRUCTURE_TYPE_COPY_BUFFER_INFO_2 };
	copy.srcBuffer = room.m_buffer;
	copy.dstBuffer = to.m_buffer;
	copy.regionCount = 1;
	copy.pRegions = &region;
	vk.CmdCopyBuffer2(commands, &copy);
}
template <typename T> bool CopyToCard(VkCommandBuffer commands, const std::vector<T> &from, VkBufferUsageFlags usage, Buffer &to)
{
	const VkDeviceSize size = from.size() * sizeof(T);
	const Room room = TakeRoom(size);
	if (!room.m_data || !to.Create(size, usage | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::CARD))
		return false;
	memcpy(room.m_data, from.data(), size);
	CopyRoom(commands, room, size, to);
	return true;
}

// Makes the tree when there is none of that size. needed: memory for the work
bool PrepareTree(VkAccelerationStructureBuildGeometryInfoKHR &build, const uint32_t *counts, RayTree &tree, VkDeviceSize &needed)
{
	VkAccelerationStructureBuildSizesInfoKHR sizes = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
	vk.GetAccelerationStructureBuildSizesKHR(g_card.m_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, counts, &sizes);
	if (tree.m_buffer.m_size < sizes.accelerationStructureSize)
	{
		tree.Destroy();
		if (!tree.Create(build.type, sizes.accelerationStructureSize))
			return false;
	}
	build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	build.dstAccelerationStructure = tree.m_tree;
	needed = sizes.buildScratchSize;
	return true;
}
bool BuildTree(VkCommandBuffer commands, VkAccelerationStructureBuildGeometryInfoKHR &build, const uint32_t *counts, const VkAccelerationStructureBuildRangeInfoKHR *ranges, RayTree &tree, Buffer &work)
{
	VkDeviceSize needed;
	if (!PrepareTree(build, counts, tree, needed))
		return false;
	if (work.m_size < needed + WORK_ALIGNMENT)
	{
		work.Destroy();
		if (!work.Create(needed + WORK_ALIGNMENT, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::CARD))
			return false;
	}
	build.scratchData.deviceAddress = (work.m_address + WORK_ALIGNMENT - 1) / WORK_ALIGNMENT * WORK_ALIGNMENT;
	vk.CmdBuildAccelerationStructuresKHR(commands, 1, &build, &ranges);
	return true;
}

template <typename T> bool IsSame(const std::vector<T> &one, const std::vector<T> &other) { return one.size() == other.size() && (one.empty() || !memcmp(one.data(), other.data(), one.size() * sizeof(T))); }

void ForgetTriangles(PathMesh &mesh)
{
	mesh.m_vertices = {};
	mesh.m_indices = {};
	mesh.m_triangleMaterials = {};
}
}

bool RayTree::Create(VkAccelerationStructureTypeKHR type, VkDeviceSize size)
{
	if (!m_buffer.Create(size, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, Buffer::CARD))
		return false;
	VkAccelerationStructureCreateInfoKHR info = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
	info.buffer = m_buffer.m_buffer;
	info.size = size;
	info.type = type;
	if (!CheckVulkan(vk.CreateAccelerationStructureKHR(g_card.m_device, &info, NULL, &m_tree), "vkCreateAccelerationStructureKHR"))
	{
		Destroy();
		return false;
	}
	VkAccelerationStructureDeviceAddressInfoKHR address = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR };
	address.accelerationStructure = m_tree;
	m_address = vk.GetAccelerationStructureDeviceAddressKHR(g_card.m_device, &address);
	return true;
}
void RayTree::Destroy()
{
	DestroyTree(m_tree);
	m_buffer.Destroy();
	*this = RayTree();
}

void PathWorld::Clear()
{
	SetTextures(NULL, 0);
	SetSky({});
	SetReference(m_lightMap, (IDirect3DBaseTexture9 *)NULL);
	m_newGround.clear();
	m_ground.Destroy();
	m_mesh = PathMesh();
	m_isNew = false;
	m_pictures.Destroy();
	m_track.Destroy();
	m_leafPlaces.clear();
	m_leafIndices.Destroy();
	for (RayTree &tree : m_leaves)
		tree.Destroy();
	for (RayTree &tree : m_cameraLeaves)
		tree.Destroy();
	for (Buffer &work : m_cameraLeavesWork)
		work.Destroy();
}
void PathWorld::Close()
{
	Clear();
	ClearThings();
	for (auto &model : m_models)
		model.second.Destroy();
	m_models.clear();
	m_scene.Destroy();
	m_sceneWork.Destroy();
	m_glowTree.Destroy();
	m_glowWork.Destroy();
	m_glowScene.Destroy();
	m_glowSceneWork.Destroy();
	m_litGlows.Destroy();
	m_modelWork.Destroy();
}

void PathWorld::Take(PathMesh *mesh)
{
	Clear();
	if (!mesh || mesh->m_indices.empty())
		return;
	std::swap(m_mesh, *mesh);
	m_isNew = true;
}
void PathWorld::SetTextures(IDirect3DBaseTexture9 *const *textures, int count)
{
	for (size_t i = count; i < m_textures.size(); i++)
		SetReference(m_textures[i], (IDirect3DBaseTexture9 *)NULL);
	m_textures.resize(count);
	for (int i = 0; i < count; i++)
		SetReference(m_textures[i], textures[i]);
}

void PathWorld::SetGround(const PathGround &ground)
{
	SetReference(m_lightMap, ground.m_lightMap);
	m_newGround.resize(1);
	std::copy(ground.m_sky, ground.m_sky + 3, m_newGround[0].m_sky);
	memcpy(m_newGround[0].m_sun, ground.m_sun, sizeof(m_newGround[0].m_sun));
}
void PathWorld::SetSky(const PathSky &sky)
{
	IDirect3DBaseTexture9 *textures[3];
	for (int i = 0; i < 3; i++)
	{
		textures[i] = m_sky.m_textures[i];
		SetReference(textures[i], sky.m_textures[i]);
	}
	m_sky = sky;
	std::copy(textures, textures + 3, m_sky.m_textures);
}
SkyValues PathWorld::GetSky() const
{
	SkyValues values;
	memcpy(values.m_sky, &m_sky, sizeof(values.m_sky));
	for (int i = 0; i < 3; i++)
		values.m_slots[i] = GetSlot(m_sky.m_textures[i]);
	// The painted sky is darker than one that lights the shade, and the sun is fitted to it
	const float SUN_LIGHT = 2.6f, SKY_LIGHT = 2.8f;
	static const float bright[3] = { 0.2126f, 0.7152f, 0.0722f };
	const auto toLight = [](float number) { return powf(std::clamp(number, 0.0f, 1.0f), 2.2f); };
	// How bright something white is that lies flat in the sun. The exposure makes the tracks more alike, but leaves an evening darker than a day
	float white = 0.0f;
	for (int i = 0; i < 3; i++)
	{
		values.m_sunLight[i] = toLight(m_sky.m_sunColor[i]) * m_sky.m_sunIntensity * SUN_LIGHT;
		white += values.m_sunLight[i] * bright[i] * std::max(m_sky.m_toSun[1], 0.0f);
		for (int j = 0; j < PathSky::GRADIENT_SIZE; j++)
			white += toLight(m_sky.m_gradient[j][i] * m_sky.m_domeAmbient) * bright[i] * SKY_LIGHT * 2.0f * (1.0f - (j + 0.5f) / PathSky::GRADIENT_SIZE) / PathSky::GRADIENT_SIZE;
	}
	values.m_skyLight = SKY_LIGHT;
	values.m_exposure = white > 0.0f ? powf(WHITE / white, 0.7f) : 1.0f;
	return values;
}

int PathWorld::AddModel(PathMesh *mesh)
{
	Model &model = m_models[++m_lastModel];
	std::swap(model.m_mesh, *mesh);
	return m_lastModel;
}
void PathWorld::ChangeModel(int number, PathMesh *mesh)
{
	const auto found = m_models.find(number);
	if (found == m_models.end())
		return;
	std::swap(found->second.m_mesh, *mesh);
	found->second.m_isNew = true;
}
void PathWorld::RemoveModel(int number)
{
	const auto found = m_models.find(number);
	if (found == m_models.end())
		return;
	found->second.Destroy();
	m_models.erase(found);
}
void PathWorld::AddThing(const PathThing &thing)
{
	const auto found = m_models.find(thing.m_model);
	if (found == m_models.end())
		return;
	Thing added = { thing.m_object, thing.m_model, {}, thing.m_hiddenFrom, (uint32_t)m_thingMaterials.size(), {} };
	memcpy(added.m_place, thing.m_place, sizeof(added.m_place));
	if (thing.m_dirt)
		memcpy(added.m_dirt, thing.m_dirt, sizeof(added.m_dirt));
	m_things.push_back(added);
	const size_t count = found->second.m_mesh.m_materials.size();
	m_thingMaterials.insert(m_thingMaterials.end(), thing.m_materials, thing.m_materials + count);
	for (size_t i = 0; i < count; i++)
	{
		for (IDirect3DBaseTexture9 *texture : { thing.m_textures[i], thing.m_damagedTextures[i] })
		{
			m_thingTextures.push_back(NULL);
			SetReference(m_thingTextures.back(), texture);
		}
	}
}
static const int MOST_GLOWS = 16384;

void PathWorld::SetGlows(const PathGlow *glows, int count)
{
	for (PathGlow &glow : m_glows)
		SetReference(glow.m_texture, (IDirect3DBaseTexture9 *)NULL);
	m_glows.assign(glows, glows + std::min(count, MOST_GLOWS));
	for (PathGlow &glow : m_glows)
	{
		IDirect3DBaseTexture9 *texture = glow.m_texture;
		glow.m_texture = NULL;
		SetReference(glow.m_texture, texture);
	}
}
void PathWorld::ClearThings()
{
	SetGlows(NULL, 0);
	m_lamps.clear();
	for (IDirect3DBaseTexture9 *&texture : m_thingTextures)
		SetReference(texture, (IDirect3DBaseTexture9 *)NULL);
	m_thingTextures.clear();
	m_thingMaterials.clear();
	m_things.clear();
}

void RayModel::Destroy()
{
	m_triangles.Destroy();
	m_trianglesBefore.Destroy();
	m_tree.Destroy();
	*this = RayModel();
}
bool RayModel::Copy(VkCommandBuffer commands, const PathMesh &mesh)
{
	const size_t numTriangles = mesh.m_triangleMaterials.size(), numVertices = mesh.m_vertices.size();
	if (!numTriangles)
		return false;
	const VkDeviceSize indicesAt = numVertices * sizeof(PathVertex), materialsAt = indicesAt + numTriangles * 3 * sizeof(uint32_t), size = materialsAt + numTriangles * sizeof(uint32_t);
	const Room room = TakeRoom(size);
	if (!room.m_data || (m_triangles.m_size < size && (m_triangles.Destroy(), !m_triangles.Create(size, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::CARD))))
		return false;
	memcpy(room.m_data, mesh.m_vertices.data(), indicesAt);
	uint32_t *indices = (uint32_t *)((char *)room.m_data + indicesAt), *materials = (uint32_t *)((char *)room.m_data + materialsAt), count = 0;
	// First what stops every ray: the card does not have to ask the shader there
	for (int isOpen = 0; isOpen < 2; isOpen++)
	{
		if (isOpen)
			m_firstOpen = count;
		for (size_t i = 0; i < numTriangles; i++)
		{
			const PathMaterial &material = mesh.m_materials[mesh.m_triangleMaterials[i]];
			if ((material.m_cut >= 0.0f || material.m_flags & PathMaterial::MIXED) != (isOpen != 0))
				continue;
			memcpy(indices + count * 3, &mesh.m_indices[i * 3], 3 * sizeof(uint32_t));
			materials[count++] = mesh.m_triangleMaterials[i];
		}
	}
	CopyRoom(commands, room, size, m_triangles);
	m_vertices = m_triangles.m_address;
	m_indices = m_vertices + indicesAt;
	m_triangleMaterials = m_vertices + materialsAt;
	m_numTriangles = (uint32_t)numTriangles;
	m_numVertices = (uint32_t)numVertices;
	return true;
}

static VkAccelerationStructureGeometryKHR DescribeGeometry(VkDeviceAddress vertices, uint32_t size, uint32_t numVertices, VkDeviceAddress indices, bool isOpen)
{
	VkAccelerationStructureGeometryKHR geometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
	geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
	// Each one is asked for once, as a mixed one is there by chance
	geometry.flags = isOpen ? VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR : VK_GEOMETRY_OPAQUE_BIT_KHR;
	VkAccelerationStructureGeometryTrianglesDataKHR &triangles = geometry.geometry.triangles;
	triangles = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR };
	triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
	triangles.vertexData.deviceAddress = vertices;
	triangles.vertexStride = size;
	triangles.maxVertex = numVertices - 1;
	triangles.indexType = VK_INDEX_TYPE_UINT32;
	triangles.indexData.deviceAddress = indices;
	return geometry;
}
static void DescribeTriangles(const RayModel &model, VkAccelerationStructureGeometryKHR *geometries, VkAccelerationStructureBuildRangeInfoKHR *ranges)
{
	const uint32_t counts[2] = { model.m_firstOpen, model.m_numTriangles - model.m_firstOpen };
	for (int i = 0; i < 2; i++)
	{
		geometries[i] = DescribeGeometry(model.m_vertices, sizeof(PathVertex), model.m_numVertices, model.m_indices, i != 0);
		ranges[i] = { counts[i], i * model.m_firstOpen * 3 * (uint32_t)sizeof(uint32_t), 0, 0 };
	}
}

// Many at once, side by side: with a wait after each one the drivers and wipers of eight cars take 2.4 ms instead of 0.5
static void BuildTrees(VkCommandBuffer commands, const std::vector<RayModel *> &models, bool isFast, Buffer &work)
{
	const VkDeviceSize most = 32 << 20;		// of memory for the work at once, but for a single large one
	struct Shape
	{
		VkAccelerationStructureGeometryKHR m_geometries[2];
		VkAccelerationStructureBuildRangeInfoKHR m_ranges[2];
	};
	std::vector<Shape> shapes(models.size());
	std::vector<VkAccelerationStructureBuildGeometryInfoKHR> builds;
	std::vector<const VkAccelerationStructureBuildRangeInfoKHR *> ranges;
	std::vector<VkDeviceSize> places;
	VkDeviceSize used = 0;
	const auto flush = [&]()
	{
		if (work.m_size < used + WORK_ALIGNMENT)
		{
			work.Destroy();
			if (!work.Create(used + WORK_ALIGNMENT, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::CARD))
				used = 0;
		}
		if (used)
		{
			for (size_t i = 0; i < builds.size(); i++)
				builds[i].scratchData.deviceAddress = (work.m_address + WORK_ALIGNMENT - 1) / WORK_ALIGNMENT * WORK_ALIGNMENT + places[i];
			vk.CmdBuildAccelerationStructuresKHR(commands, (uint32_t)builds.size(), builds.data(), ranges.data());
			// For the rays, and for the next ones that use the same memory for the work
			Wait(commands, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
				VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
		}
		builds.clear();
		ranges.clear();
		places.clear();
		used = 0;
	};
	for (size_t n = 0; n < models.size(); n++)
	{
		RayModel &model = *models[n];
		Shape &shape = shapes[n];
		const uint32_t counts[2] = { model.m_firstOpen, model.m_numTriangles - model.m_firstOpen };
		DescribeTriangles(model, shape.m_geometries, shape.m_ranges);
		VkAccelerationStructureBuildGeometryInfoKHR build = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
		build.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
		build.flags = isFast ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR : VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
		build.geometryCount = 2;
		build.pGeometries = shape.m_geometries;
		VkDeviceSize needed;
		if (!PrepareTree(build, counts, model.m_tree, needed))
			continue;
		if (used + needed > most)
			flush();
		builds.push_back(build);
		ranges.push_back(shape.m_ranges);
		places.push_back(used);
		used += (needed + WORK_ALIGNMENT - 1) / WORK_ALIGNMENT * WORK_ALIGNMENT;
	}
	flush();
}

// The triangles of the last picture may still be read, and its trees
static void WaitForLastPicture(VkCommandBuffer commands)
{
	Wait(commands, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
		VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
}
static void WaitForCopies(VkCommandBuffer commands)
{
	Wait(commands, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
}

// The leaves of trees turn to whoever looks. Triangles stand still, but boxes, in which the shader can turn them, cost up to a third of the time of all rays.
// So there are some sets of them. Three turn to the sun and to both sides of it, and a ray takes the one that turns to it most: for shadows that is the right one. The fourth turns to the camera, in each picture
// way: from the eye, times any length. Four leaves at once: there are up to 37000, in each picture, and one by one they took a sixth of all the time of the processor
typedef PathWorld::Four Four;
static Four Repeat(float value) { return Four{ value, value, value, value }; }
static Four GetRoot(Four of)
{
#ifdef __SSE2__
	return (Four)_mm_sqrt_ps((__m128)of);
#else
	for (int i = 0; i < 4; i++)
		of[i] = sqrtf(of[i]);
	return of;
#endif
}
// The same numbers as rows
static void Turn(Four &a, Four &b, Four &c, Four &d)
{
	const Four ab = __builtin_shufflevector(a, b, 0, 4, 1, 5), cd = __builtin_shufflevector(c, d, 0, 4, 1, 5), abEnd = __builtin_shufflevector(a, b, 2, 6, 3, 7), cdEnd = __builtin_shufflevector(c, d, 2, 6, 3, 7);
	a = __builtin_shufflevector(ab, cd, 0, 1, 4, 5);
	b = __builtin_shufflevector(ab, cd, 2, 3, 6, 7);
	c = __builtin_shufflevector(abEnd, cdEnd, 0, 1, 4, 5);
	d = __builtin_shufflevector(abEnd, cdEnd, 2, 3, 6, 7);
}
static void WriteLeaves(const PathWorld::Leaves &leaves, const Four *way, float *to)
{
	const Four none = {}, wideSquared = way[0] * way[0] + way[2] * way[2], wide = GetRoot(wideSquared), all = GetRoot(wideSquared + way[1] * way[1]);
	const auto isWide = wide > all * Repeat(1.0e-4f);
	const Four divided = isWide ? wide : Repeat(1.0f), x = isWide ? way[2] / divided : Repeat(1.0f), z = isWide ? -way[0] / divided : none, length = all > Repeat(1.0e-6f) ? all : Repeat(1.0e-6f);
	const Four height = leaves.m_halfHeight / length;
	Four places[4] = { leaves.m_place[0], leaves.m_place[1], leaves.m_place[2], none }, sides[4] = { x * leaves.m_halfWidth, none, z * leaves.m_halfWidth, none };
	Four ups[4] = { way[1] * z * height, (way[2] * x - way[0] * z) * height, -way[1] * x * height, none };
	Turn(places[0], places[1], places[2], places[3]);
	Turn(sides[0], sides[1], sides[2], sides[3]);
	Turn(ups[0], ups[1], ups[2], ups[3]);
	for (int i = 0; i < 4; i++)
	{
		const Four corners[4] = { places[i] - sides[i] + ups[i], places[i] + sides[i] + ups[i], places[i] + sides[i] - ups[i], places[i] - sides[i] - ups[i] };
		memcpy(to + i * 16, corners, sizeof(corners));		// in order and without gaps, as this memory is slow in any other way
	}
}
// For a camera only the corners are others than the last time, when the tree is there already. Else the whole track is in it too
bool PathWorld::BuildLeaves(VkCommandBuffer commands, VkDeviceAddress corners, bool isForCamera, RayTree &tree, Buffer &work)
{
	VkAccelerationStructureGeometryKHR geometries[3];
	VkAccelerationStructureBuildRangeInfoKHR ranges[3];
	DescribeTriangles(m_track, geometries, ranges);
	const uint32_t numCorners = m_numLeaves * 4;
	geometries[2] = DescribeGeometry(corners, 4 * sizeof(float), numCorners, m_leafIndices.m_address, true);		// PICTURES in path.glsl
	ranges[2] = { numCorners / 2, 0, 0, 0 };
	if (isForCamera)
		ranges[0].primitiveCount = ranges[1].primitiveCount = 0;
	const uint32_t counts[3] = { ranges[0].primitiveCount, ranges[1].primitiveCount, ranges[2].primitiveCount };
	VkAccelerationStructureBuildGeometryInfoKHR build = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
	build.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
	build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR | (isForCamera ? VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR : 0);
	build.geometryCount = 3;
	build.pGeometries = geometries;
	if (!isForCamera || !tree.m_tree)
		return BuildTree(commands, build, counts, ranges, tree, work);
	build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR;
	build.srcAccelerationStructure = build.dstAccelerationStructure = tree.m_tree;
	build.scratchData.deviceAddress = (work.m_address + WORK_ALIGNMENT - 1) / WORK_ALIGNMENT * WORK_ALIGNMENT;		// less than the first time
	const VkAccelerationStructureBuildRangeInfoKHR *all = ranges;
	vk.CmdBuildAccelerationStructuresKHR(commands, 1, &build, &all);
	return true;
}
// Those that stand still
bool PathWorld::BuildPictures(VkCommandBuffer commands)
{
	const size_t count = m_numLeaves;
	memcpy(m_leafSun, m_sky.m_toSun, sizeof(m_leafSun));
	const float *sun = m_leafSun, wide = sqrtf(sun[0] * sun[0] + sun[2] * sun[2]);
	float ways[NUM_LEAF_SETS][3] = { { sun[0], sun[1], sun[2] }, { 1.0f, 0.0f, 0.0f } };		// GetLeafSet in path.glsl
	if (wide > 1.0e-4f)
	{
		ways[1][0] = sun[2] / wide;
		ways[1][2] = -sun[0] / wide;
	}
	ways[2][0] = sun[1] * ways[1][2];
	ways[2][1] = sun[2] * ways[1][0] - sun[0] * ways[1][2];
	ways[2][2] = -sun[1] * ways[1][0];
	std::vector<uint32_t> indices(count * 6);
	for (size_t i = 0; i < indices.size(); i++)
		indices[i] = (uint32_t)(i / 6 * 4 + "\0\1\2\0\2\3"[i % 6]);
	Buffer corners[NUM_LEAF_SETS], work[NUM_LEAF_SETS];
	m_leafIndices.Destroy();
	bool isGood = CopyToCard(commands, indices, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, m_leafIndices);
	std::vector<float> places(m_leafPlaces.size() * LEAF_ROOM);
	for (int set = 0; set < NUM_LEAF_SETS && isGood; set++)
	{
		const Four way[3] = { Repeat(ways[set][0]), Repeat(ways[set][1]), Repeat(ways[set][2]) };
		for (size_t i = 0; i < m_leafPlaces.size(); i++)
			WriteLeaves(m_leafPlaces[i], way, &places[i * LEAF_ROOM]);
		isGood = CopyToCard(commands, places, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, corners[set]);
	}
	Wait(commands, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
	VkDeviceSize size = 0;
	for (int set = 0; set < NUM_LEAF_SETS; set++)
	{
		isGood = isGood && BuildLeaves(commands, corners[set].m_address, false, m_leaves[set], work[set]);
		size += m_leaves[set].m_buffer.m_size;
		corners[set].Destroy();
		work[set].Destroy();
	}
	Wait(commands, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
		VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
	if (getenv("FLATOUT_STATS"))
		fprintf(stderr, "leaves: %u pictures, trees of %.1f MB\n", (unsigned)count, size / 1048576.0);
	return isGood;
}
// Those that turn to the cameras. BuildScene waits for them
void PathWorld::TurnLeaves(VkCommandBuffer commands)
{
	if (m_leafPlaces.empty())
		return;
	Wait(commands, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
		VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
	for (size_t camera = 0; camera < m_cameras.size(); camera++)
	{
		const Room room = TakeRoom(m_leafPlaces.size() * LEAF_ROOM * sizeof(float), 64);
		if (!room.m_data)
			return;
		const Four from[3] = { Repeat(m_cameras[camera][0]), Repeat(m_cameras[camera][1]), Repeat(m_cameras[camera][2]) };
		float *to = (float *)room.m_data;
		for (const Leaves &leaves : m_leafPlaces)
		{
			const Four way[3] = { leaves.m_place[0] - from[0], leaves.m_place[1] - from[1], leaves.m_place[2] - from[2] };
			WriteLeaves(leaves, way, to);
			to += LEAF_ROOM;
		}
		BuildLeaves(commands, room.m_address, true, m_cameraLeaves[camera], m_cameraLeavesWork[camera]);
	}
}

// They move with each picture, so their tree is built each time. False: there are none
bool PathWorld::BuildGlows(VkCommandBuffer commands)
{
	const uint32_t count = (uint32_t)m_glows.size();
	const Room room = TakeRoom(std::max<uint32_t>(count, 1) * sizeof(VkAabbPositionsKHR));
	if (!count || !room.m_data)
		return false;
	for (uint32_t i = 0; i < count; i++)
	{
		const PathGlow &glow = m_glows[i];
		float least[3], most[3];
		const float radius = 1.4143f * sqrtf(glow.m_right[0] * glow.m_right[0] + glow.m_right[1] * glow.m_right[1]);
		for (int j = 0; j < 3; j++)
		{
			const float reach = glow.m_flags & PathGlow::TURNS ? radius : fabsf(glow.m_right[j]) + (glow.m_flags & PathGlow::STREAK ? glow.m_up[0] + 0.05f : fabsf(glow.m_up[j]) + 0.01f);		// from far away the shader makes streaks wider
			least[j] = glow.m_place[j] - reach;
			most[j] = glow.m_place[j] + reach;
		}
		((VkAabbPositionsKHR *)room.m_data)[i] = { least[0], least[1], least[2], most[0], most[1], most[2] };
	}
	VkAccelerationStructureGeometryKHR geometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
	geometry.geometryType = VK_GEOMETRY_TYPE_AABBS_KHR;
	geometry.flags = VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR;		// each one counts once
	geometry.geometry.aabbs = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_AABBS_DATA_KHR };
	geometry.geometry.aabbs.data.deviceAddress = room.m_address;
	geometry.geometry.aabbs.stride = sizeof(VkAabbPositionsKHR);
	VkAccelerationStructureBuildGeometryInfoKHR build = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
	build.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
	build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
	build.geometryCount = 1;
	build.pGeometries = &geometry;
	const VkAccelerationStructureBuildRangeInfoKHR range = { count, 0, 0, 0 };
	Wait(commands, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
		VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
	return BuildTree(commands, build, &count, &range, m_glowTree, m_glowWork);		// BuildScene waits for it
}

// A tree of trees
static void BuildTop(VkCommandBuffer commands, const VkAccelerationStructureInstanceKHR *instances, uint32_t count, RayTree &tree, Buffer &work)
{
	const Room room = TakeRoom(count * sizeof(instances[0]));
	if (!room.m_data)
		return;
	memcpy(room.m_data, instances, count * sizeof(instances[0]));
	VkAccelerationStructureGeometryKHR geometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
	geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
	geometry.geometry.instances = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR };
	geometry.geometry.instances.data.deviceAddress = room.m_address;
	VkAccelerationStructureBuildGeometryInfoKHR build = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
	build.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
	build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
	build.geometryCount = 1;
	build.pGeometries = &geometry;
	const VkAccelerationStructureBuildRangeInfoKHR range = { count, 0, 0, 0 };
	BuildTree(commands, build, &count, &range, tree, work);
}

VkDeviceAddress PathWorld::BuildScene(VkCommandBuffer commands)
{
	static std::vector<VkAccelerationStructureInstanceKHR> instances;		// they keep their memory, it is a megabyte for each picture
	instances.clear();
	const Room values = TakeRoom((m_things.size() + 1) * sizeof(ThingValues));
	if (!values.m_data)
		return 0;
	uint32_t numThings = 0;
	const bool hasGlows = BuildGlows(commands);
	TurnLeaves(commands);
	const float still[4][3] = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } };
	const auto add = [&](const RayTree &tree, const float (*place)[3], uint32_t seenBy)
	{
		VkAccelerationStructureInstanceKHR instance = {};
		for (int i = 0; i < 12; i++)
			instance.transform.matrix[i % 3][i / 3] = place[i / 3][i % 3];
		instance.instanceCustomIndex = numThings;
		instance.mask = seenBy;
		instance.accelerationStructureReference = tree.m_address;
		instances.push_back(instance);
	};
	VkAccelerationStructureInstanceKHR glows = {};
	if (hasGlows)
	{
		add(m_glowTree, still, 0xFF);
		glows = instances.back();
		instances.clear();
	}
	const auto addModel = [&](const RayModel &model, const float (*place)[3], const float (*placeBefore)[3], uint32_t seenBy, uint32_t firstMaterial, const Thing *thing)
	{
		add(model.m_tree, place, seenBy);
		ThingValues added = { {}, model.m_vertices, model.m_indices, model.m_triangleMaterials, model.m_firstOpen, firstMaterial, {}, model.m_verticesBefore, {} };
		memcpy(added.m_place, place, sizeof(added.m_place));
		memcpy(added.m_placeBefore, placeBefore, sizeof(added.m_placeBefore));
		if (thing)
			memcpy(added.m_dirt, thing->m_dirt, sizeof(added.m_dirt));
		memcpy((char *)values.m_data + numThings++ * sizeof(added), &added, sizeof(added));		// one after the other: this memory may be slow to read
	};
	// They belong to the track, which is the first thing. All but cameras see one of the sets
	for (int i = 0; i < NUM_LEAF_SETS && !m_leafPlaces.empty(); i++)
		add(m_leaves[i], still, 0x10 << i);
	for (size_t i = 0; i < m_cameras.size() && !m_leafPlaces.empty(); i++)
		add(m_cameraLeaves[i], still, 1 << i);
	addModel(m_track, still, still, m_leafPlaces.empty() ? 0x8F : 0x0F, 0, NULL);		// always the first one
	std::unordered_map<const void *, const Thing *> before;		// only for what is not where the order of the last picture says
	size_t moved = 0;		// by how many places that is moved, as things come and go
	const auto findBefore = [&](size_t number) -> const Thing &
	{
		const Thing &thing = m_things[number];
		for (size_t step : { (size_t)0, (size_t)1, ~(size_t)0 })
		{
			const size_t other = number + moved + step;		// beyond 0 it is very large
			if (other < m_thingsBefore.size() && m_thingsBefore[other].m_object == thing.m_object && m_thingsBefore[other].m_model == thing.m_model)
			{
				moved += step;
				return m_thingsBefore[other];
			}
		}
		if (before.empty())
		{
			before.reserve(m_thingsBefore.size());
			for (const Thing &other : m_thingsBefore)
				before[other.m_object] = &other;
		}
		const auto found = before.find(thing.m_object);
		if (found == before.end() || found->second->m_model != thing.m_model)
			return thing;
		moved = (size_t)(found->second - m_thingsBefore.data()) - number;
		return *found->second;
	};
	for (size_t i = 0; i < m_things.size(); i++)
	{
		const Thing &thing = m_things[i];
		const auto model = m_models.find(thing.m_model);
		if (model != m_models.end() && model->second.m_tree.m_tree)
			addModel(model->second, thing.m_place, findBefore(i).m_place, 0x8F & ~thing.m_hiddenFrom, (uint32_t)m_mesh.m_materials.size() + thing.m_firstMaterial, &thing);
	}
	m_thingsBefore = m_things;

	// The last picture may still follow its rays, or build
	Wait(commands, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
		VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
	BuildTop(commands, instances.data(), (uint32_t)instances.size(), m_scene, m_sceneWork);
	if (hasGlows)
		BuildTop(commands, &glows, 1, m_glowScene, m_glowSceneWork);
	Wait(commands, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
	return values.m_address;
}

WorldValues PathWorld::Update(VkCommandBuffer commands, bool &hasChanged)
{
	WorldValues values = {};
	hasChanged = true;
	const bool isNew = m_isNew;
	if (m_isNew)
	{
		m_isNew = false;
		Buffer work;		// much more than all others need
		WaitForLastPicture(commands);
		if (m_track.Copy(commands, m_mesh))
		{
			WaitForCopies(commands);
			BuildTrees(commands, std::vector<RayModel *>(1, &m_track), false, work);
		}
		work.Destroy();
		m_numLeaves = (uint32_t)m_mesh.m_pictures.size();
		m_leafPlaces.assign((m_numLeaves + 3) / 4, Leaves());
		for (uint32_t i = 0; i < m_numLeaves; i++)
		{
			const PathPicture &picture = m_mesh.m_pictures[i];
			Leaves &leaves = m_leafPlaces[i / 4];
			for (int j = 0; j < 3; j++)
				leaves.m_place[j][i % 4] = picture.m_place[j];
			leaves.m_halfWidth[i % 4] = picture.m_halfWidth;
			leaves.m_halfHeight[i % 4] = picture.m_halfHeight;
		}
		if (!m_mesh.m_pictures.empty())
			CopyToCard(commands, m_mesh.m_pictures, 0, m_pictures);		// BuildPictures waits for it
		m_mesh.m_pictures = {};
		if (!m_track.m_tree.m_tree || (!m_leafPlaces.empty() && !BuildPictures(commands)))
			Clear();
		else if (getenv("FLATOUT_STATS"))
			fprintf(stderr, "track: %u triangles, %u of them open, %u vertices, %u materials, a tree of %.1f MB\n", (unsigned)m_mesh.m_triangleMaterials.size(), (unsigned)m_mesh.m_triangleMaterials.size() - m_track.m_firstOpen,
				(unsigned)m_mesh.m_vertices.size(), (unsigned)m_mesh.m_materials.size(), m_track.m_tree.m_buffer.m_size / 1048576.0);
		ForgetTriangles(m_mesh);
	}
	if (!m_track.m_tree.m_tree)
		return values;
	if (!m_leafPlaces.empty() && memcmp(m_leafSun, m_sky.m_toSun, sizeof(m_leafSun)))
	{
		WaitForLastPicture(commands);
		BuildPictures(commands);
	}
	std::vector<RayModel *> shapes[2];		// the second ones are bent
	size_t numTriangles = 0;
	for (auto &found : m_models)
	{
		Model &model = found.second;
		model.m_verticesBefore = 0;
		if (!model.m_isNew)
			continue;
		model.m_isNew = false;
		if (shapes[0].empty() && shapes[1].empty())
			WaitForLastPicture(commands);
		numTriangles += model.m_mesh.m_triangleMaterials.size();
		if (model.m_mesh.m_isBent && model.m_numVertices == model.m_mesh.m_vertices.size())
		{
			model.m_verticesBefore = model.m_vertices;
			std::swap(model.m_triangles, model.m_trianglesBefore);
		}
		if (model.Copy(commands, model.m_mesh))
			shapes[model.m_mesh.m_isBent].push_back(&model);
		else		// some have nothing to show
			model.Destroy();
		ForgetTriangles(model.m_mesh);
	}
	const bool hasNewGround = !m_newGround.empty();
	if (hasNewGround)
	{
		if (shapes[0].empty() && shapes[1].empty())
			WaitForLastPicture(commands);
		m_ground.Destroy();
		CopyToCard(commands, m_newGround, 0, m_ground);
		m_newGround.clear();
	}
	const unsigned numNew = (unsigned)(shapes[0].size() + shapes[1].size());
	if (numNew || hasNewGround)
		WaitForCopies(commands);
	for (int isBent = 0; isBent < 2; isBent++)
		BuildTrees(commands, shapes[isBent], isBent != 0, m_modelWork);
	if (!shapes[0].empty() && getenv("FLATOUT_STATS"))
		fprintf(stderr, "things: %u new or changed models with %u triangles, %u things\n", numNew, (unsigned)numTriangles, (unsigned)m_things.size());
	const VkDeviceAddress things = BuildScene(commands);
	// Each time, as a texture may get its slot later
	m_materials.clear();
	const bool isDeep = GetPortOption(OPTION_RELIEF) > 1.0f;
	const auto add = [&](const PathMaterial &material, IDirect3DBaseTexture9 *texture, IDirect3DBaseTexture9 *damagedTexture)
	{
		WorldMaterial added = { GetSlot(texture), GetSlot(damagedTexture), material.m_flags, material.m_cut, 0, 1.0f, 0.0f, 0.0f };
		const int kind = texture ? texture->m_material % MATERIAL_HAS_NORMALS : MATERIAL_ROUGH, maps = texture ? texture->m_material / MATERIAL_HAS_NORMALS & 3 : 0;
		added.m_mapSlot = maps ? GetSlot(texture->m_maps) : 0;
		if (added.m_mapSlot)
			added.m_flags |= maps * MAP_NORMALS;
		if (texture && isDeep)
			added.m_flags |= texture->m_material / MATERIAL_RELIEF * RELIEF;
		if (kind == MATERIAL_ICE)
			added.m_flags |= PathMaterial::ICE;
		if (g_materials[kind].m_reflectance > 0.0f || (added.m_mapSlot && maps & 2))
		{
			// What the table mirrors of metal is that of paint and bare places together
			added.m_metal = kind == MATERIAL_METAL ? 0.5f : 0.0f;
			added.m_roughness = g_materials[kind].m_roughness;
			added.m_reflectance = kind == MATERIAL_METAL || g_materials[kind].m_reflectance <= 0.0f ? 0.04f : g_materials[kind].m_reflectance;
		}
		m_materials.push_back(added);
	};
	for (size_t i = 0; i < m_mesh.m_materials.size(); i++)
		add(m_mesh.m_materials[i], i < m_textures.size() ? m_textures[i] : NULL, m_mesh.m_materials[i].m_flags & PathMaterial::GROUND && m_ground.m_address ? m_lightMap : NULL);
	for (size_t i = 0; i < m_thingMaterials.size(); i++)
		add(m_thingMaterials[i], m_thingTextures[i * 2], m_thingTextures[i * 2 + 1]);
	const Room room = TakeRoom(m_materials.size() * sizeof(WorldMaterial)), lamps = TakeRoom(std::max<size_t>(m_lamps.size(), 1) * sizeof(PathLamp)), glows = TakeRoom(std::max<size_t>(m_glows.size(), 1) * sizeof(WorldGlow));
	if (!things || !room.m_data || !lamps.m_data || !glows.m_data || !m_scene.m_tree)
		return values;
	memcpy(room.m_data, m_materials.data(), m_materials.size() * sizeof(WorldMaterial));
	// The light of the sun is as large as it likes, and the exposure makes numbers of it. Those of the lamps are such numbers
	const float light = 1.0f / GetSky().m_exposure;
	for (size_t i = 0; i < m_lamps.size(); i++)
	{
		PathLamp lamp = m_lamps[i];
		for (float &color : lamp.m_color)
			color *= light;
		memcpy((char *)lamps.m_data + i * sizeof(lamp), &lamp, sizeof(lamp));
	}
	bool hasNewGlows = m_glows.size() != m_lastGlows.size();
	uint32_t hasSmoke = 0;
	for (size_t i = 0; i < m_glows.size(); i++)
	{
		const PathGlow &from = m_glows[i];
		WorldGlow glow;
		memcpy(glow.m_glow, &from, sizeof(glow.m_glow));
		for (size_t j = 0; j < 3; j++)
			glow.m_glow[offsetof(PathGlow, m_color) / sizeof(float) + j] *= from.m_flags & PathGlow::COVERS ? 1.0f : light;
		glow.m_flags = from.m_flags;
		if ((from.m_flags & (PathGlow::COVERS | PathGlow::ROUND | PathGlow::STREAK)) == PathGlow::COVERS)
			hasSmoke = 1;
		glow.m_slot = GetSlot(from.m_texture);
		memcpy((char *)glows.m_data + i * sizeof(glow), &glow, sizeof(glow));
		hasNewGlows = hasNewGlows || !IsStill(from.m_place, m_lastGlows[i].m_place, sizeof(glow.m_glow) / sizeof(float));
	}
	hasChanged = isNew || hasNewGlows || m_lamps.size() != m_lastLamps.size() || (!m_lamps.empty() && !IsStill(m_lamps[0].m_place, m_lastLamps[0].m_place, m_lamps.size() * sizeof(PathLamp) / sizeof(float))) || numNew || hasNewGround || m_things.size() != m_lastThings.size() || !IsSame(m_materials, m_lastMaterials);
	for (size_t i = 0; i < m_things.size() && !hasChanged; i++)
	{
		const Thing &now = m_things[i], &before = m_lastThings[i];
		hasChanged = now.m_model != before.m_model || now.m_hiddenFrom != before.m_hiddenFrom || !IsStill(now.m_place[0], before.m_place[0], 12);
	}
	if (hasChanged)		// else the first one stays, so that nothing creeps away
	{
		m_lastThings = m_things;
		m_lastLamps = m_lamps;
		m_lastGlows = m_glows;
	}
	std::swap(m_lastMaterials, m_materials);
	if (!m_litGlows.m_address && !m_glows.empty())
		m_litGlows.Create(MOST_GLOWS * sizeof(WorldGlow), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::CARD);
	values = { m_scene.m_address, things, room.m_address, m_pictures.m_address, m_ground.m_address, lamps.m_address, glows.m_address, m_glowScene.m_address, m_litGlows.m_address, (uint32_t)m_lamps.size(), m_glowScene.m_tree && m_litGlows.m_address ? (uint32_t)m_glows.size() : 0, m_glowScene.m_tree && m_litGlows.m_address ? hasSmoke : 0, 0 };
	return values;
}
