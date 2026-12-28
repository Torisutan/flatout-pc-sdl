#include "PathWorld.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace
{
const VkDeviceSize WORK_ALIGNMENT = 256;		// no card may ask for more

// In path.glsl it is Material
struct MaterialValues
{
	uint32_t m_slot, m_flags;
	float m_cut;
};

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

template <typename T> bool CopyToCard(VkCommandBuffer commands, const std::vector<T> &from, VkBufferUsageFlags usage, Buffer &to)
{
	const VkDeviceSize size = from.size() * sizeof(T);
	const Room room = TakeRoom(size);
	if (!room.m_data || !to.Create(size, usage | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::CARD))
		return false;
	memcpy(room.m_data, from.data(), size);
	VkBufferCopy2 region = { VK_STRUCTURE_TYPE_BUFFER_COPY_2 };
	region.srcOffset = room.m_offset;
	region.size = size;
	VkCopyBufferInfo2 copy = { VK_STRUCTURE_TYPE_COPY_BUFFER_INFO_2 };
	copy.srcBuffer = room.m_buffer;
	copy.dstBuffer = to.m_buffer;
	copy.regionCount = 1;
	copy.pRegions = &region;
	vk.CmdCopyBuffer2(commands, &copy);
	return true;
}

// Makes the tree when there is none of that size, and builds it
bool Build(VkCommandBuffer commands, VkAccelerationStructureBuildGeometryInfoKHR &build, const uint32_t *counts, const VkAccelerationStructureBuildRangeInfoKHR *ranges, RayTree &tree, Buffer &work)
{
	VkAccelerationStructureBuildSizesInfoKHR sizes = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
	vk.GetAccelerationStructureBuildSizesKHR(g_card.m_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, counts, &sizes);
	if (tree.m_buffer.m_size < sizes.accelerationStructureSize)
	{
		tree.Destroy();
		if (!tree.Create(build.type, sizes.accelerationStructureSize))
			return false;
	}
	if (work.m_size < sizes.buildScratchSize + WORK_ALIGNMENT)
	{
		work.Destroy();
		if (!work.Create(sizes.buildScratchSize + WORK_ALIGNMENT, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::CARD))
			return false;
	}
	build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	build.dstAccelerationStructure = tree.m_tree;
	build.scratchData.deviceAddress = (work.m_address + WORK_ALIGNMENT - 1) / WORK_ALIGNMENT * WORK_ALIGNMENT;
	vk.CmdBuildAccelerationStructuresKHR(commands, 1, &build, &ranges);
	return true;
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
	m_mesh = PathMesh();
	m_isNew = false;
	m_vertices.Destroy();
	m_indices.Destroy();
	m_triangleMaterials.Destroy();
	m_pictures.Destroy();
	m_track.Destroy();
	m_leaves.Destroy();
}
void PathWorld::Close()
{
	Clear();
	m_scene.Destroy();
	m_sceneWork.Destroy();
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

bool PathWorld::BuildTrack(VkCommandBuffer commands)
{
	// First what stops every ray: the card does not have to ask the shader there
	const size_t numTriangles = m_mesh.m_triangleMaterials.size();
	std::vector<uint32_t> indices, materials;
	indices.reserve(numTriangles * 3);
	materials.reserve(numTriangles);
	for (int isOpen = 0; isOpen < 2; isOpen++)
	{
		if (isOpen)
			m_firstOpen = (uint32_t)materials.size();
		for (size_t i = 0; i < numTriangles; i++)
		{
			const PathMaterial &material = m_mesh.m_materials[m_mesh.m_triangleMaterials[i]];
			if ((material.m_cut >= 0.0f || material.m_flags & PathMaterial::MIXED) != (isOpen != 0))
				continue;
			indices.insert(indices.end(), &m_mesh.m_indices[i * 3], &m_mesh.m_indices[i * 3] + 3);
			materials.push_back(m_mesh.m_triangleMaterials[i]);
		}
	}
	const VkBufferUsageFlags source = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
	if (!CopyToCard(commands, m_mesh.m_vertices, source, m_vertices) || !CopyToCard(commands, indices, source, m_indices) || !CopyToCard(commands, materials, 0, m_triangleMaterials))
		return false;
	Wait(commands, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);

	VkAccelerationStructureGeometryKHR geometries[2];
	const uint32_t counts[2] = { m_firstOpen, (uint32_t)materials.size() - m_firstOpen };
	VkAccelerationStructureBuildRangeInfoKHR ranges[2] = {};
	for (int i = 0; i < 2; i++)
	{
		geometries[i] = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
		geometries[i].geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
		// Each one is asked for once, as a mixed one is there by chance
		geometries[i].flags = i ? VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR : VK_GEOMETRY_OPAQUE_BIT_KHR;
		VkAccelerationStructureGeometryTrianglesDataKHR &triangles = geometries[i].geometry.triangles;
		triangles = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR };
		triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
		triangles.vertexData.deviceAddress = m_vertices.m_address;
		triangles.vertexStride = sizeof(PathVertex);
		triangles.maxVertex = (uint32_t)m_mesh.m_vertices.size() - 1;
		triangles.indexType = VK_INDEX_TYPE_UINT32;
		triangles.indexData.deviceAddress = m_indices.m_address;
		ranges[i].primitiveCount = counts[i];
		ranges[i].primitiveOffset = i * m_firstOpen * 3 * sizeof(uint32_t);
	}
	VkAccelerationStructureBuildGeometryInfoKHR build = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
	build.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
	build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
	build.geometryCount = 2;
	build.pGeometries = geometries;
	Buffer work;
	const bool isBuilt = Build(commands, build, counts, ranges, m_track, work);
	work.Destroy();
	Wait(commands, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
		VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
	if (getenv("FLATOUT_STATS"))
		fprintf(stderr, "track: %u triangles, %u of them open, %u vertices, %u materials, a tree of %.1f MB\n", (unsigned)numTriangles, (unsigned)counts[1], (unsigned)m_mesh.m_vertices.size(), (unsigned)m_mesh.m_materials.size(),
			m_track.m_buffer.m_size / 1048576.0);
	m_mesh.m_vertices = {};
	m_mesh.m_indices = {};
	m_mesh.m_triangleMaterials = {};
	return isBuilt;
}

// Triangles stand still, so these are boxes in which the picture can turn. The shader looks whether a ray hits it
bool PathWorld::BuildPictures(VkCommandBuffer commands)
{
	const uint32_t count = (uint32_t)m_mesh.m_pictures.size();
	if (!count)
		return true;
	std::vector<VkAabbPositionsKHR> boxes(count);
	for (uint32_t i = 0; i < count; i++)
	{
		const PathPicture &picture = m_mesh.m_pictures[i];
		const float radius = sqrtf(picture.m_halfWidth * picture.m_halfWidth + picture.m_halfHeight * picture.m_halfHeight), *place = picture.m_place;
		boxes[i] = { place[0] - radius, place[1] - radius, place[2] - radius, place[0] + radius, place[1] + radius, place[2] + radius };
	}
	Buffer source, work;
	if (!CopyToCard(commands, m_mesh.m_pictures, 0, m_pictures) || !CopyToCard(commands, boxes, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, source))
		return false;
	Wait(commands, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
	VkAccelerationStructureGeometryKHR geometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
	geometry.geometryType = VK_GEOMETRY_TYPE_AABBS_KHR;
	geometry.flags = VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR;
	geometry.geometry.aabbs = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_AABBS_DATA_KHR };
	geometry.geometry.aabbs.data.deviceAddress = source.m_address;
	geometry.geometry.aabbs.stride = sizeof(boxes[0]);
	VkAccelerationStructureBuildGeometryInfoKHR build = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
	build.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
	build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
	build.geometryCount = 1;
	build.pGeometries = &geometry;
	const VkAccelerationStructureBuildRangeInfoKHR range = { count, 0, 0, 0 };
	const bool isBuilt = Build(commands, build, &count, &range, m_leaves, work);
	source.Destroy();
	work.Destroy();
	Wait(commands, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
		VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
	if (getenv("FLATOUT_STATS"))
		fprintf(stderr, "leaves: %u pictures, a tree of %.1f MB\n", (unsigned)count, m_leaves.m_buffer.m_size / 1048576.0);
	m_mesh.m_pictures = {};
	return isBuilt;
}

void PathWorld::BuildScene(VkCommandBuffer commands)
{
	std::vector<VkAccelerationStructureInstanceKHR> instances;
	const RayTree *trees[] = { &m_track, &m_leaves };
	for (uint32_t kind = 0; kind < 2; kind++)
	{
		if (!trees[kind]->m_tree)
			continue;
		VkAccelerationStructureInstanceKHR instance = {};
		for (int i = 0; i < 3; i++)
			instance.transform.matrix[i][i] = 1.0f;
		instance.instanceCustomIndex = kind;
		instance.mask = 0xFF;
		instance.accelerationStructureReference = trees[kind]->m_address;
		instances.push_back(instance);
	}
	const Room room = TakeRoom(instances.size() * sizeof(instances[0]));
	if (!room.m_data)
		return;
	memcpy(room.m_data, instances.data(), instances.size() * sizeof(instances[0]));

	VkAccelerationStructureGeometryKHR geometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
	geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
	geometry.geometry.instances = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR };
	geometry.geometry.instances.data.deviceAddress = room.m_address;
	VkAccelerationStructureBuildGeometryInfoKHR build = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
	build.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
	build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
	build.geometryCount = 1;
	build.pGeometries = &geometry;
	const uint32_t count = (uint32_t)instances.size();
	const VkAccelerationStructureBuildRangeInfoKHR range = { count, 0, 0, 0 };
	// The last picture may still follow its rays, or build
	Wait(commands, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
		VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
	Build(commands, build, &count, &range, m_scene, m_sceneWork);
	Wait(commands, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
}

WorldValues PathWorld::Update(VkCommandBuffer commands)
{
	WorldValues values = {};
	if (m_isNew)
	{
		m_isNew = false;
		if (!BuildTrack(commands) || !BuildPictures(commands))
			Clear();
	}
	if (!m_track.m_tree)
		return values;
	BuildScene(commands);
	// Each time, as a texture may get its slot later
	const Room room = TakeRoom(m_mesh.m_materials.size() * sizeof(MaterialValues));
	if (!room.m_data || !m_scene.m_tree)
		return values;
	MaterialValues *to = (MaterialValues *)room.m_data;
	for (size_t i = 0; i < m_mesh.m_materials.size(); i++)
	{
		IDirect3DBaseTexture9 *texture = i < m_textures.size() ? m_textures[i] : NULL;
		*to++ = { texture && texture->GetType() == D3DRTYPE_TEXTURE ? static_cast<PathTexture *>(texture)->m_slot : 0, m_mesh.m_materials[i].m_flags, m_mesh.m_materials[i].m_cut };
	}
	values = { m_scene.m_address, m_vertices.m_address, m_indices.m_address, m_triangleMaterials.m_address, room.m_address, m_pictures.m_address, m_firstOpen, 0 };
	return values;
}
