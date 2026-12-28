// The world of the path tracer on the card: the triangles, their materials, and the trees that find what a ray hits
#ifndef PORT_PATHWORLD_H
#define PORT_PATHWORLD_H

#include "PathMemory.h"
#include "pathscene.h"

// A tree of triangles (bottom), or of such trees and their places (top)
struct RayTree
{
	bool Create(VkAccelerationStructureTypeKHR type, VkDeviceSize size);
	void Destroy();

	VkAccelerationStructureKHR m_tree = VK_NULL_HANDLE;
	VkDeviceAddress m_address = 0;
	Buffer m_buffer;
};

// In path.glsl it is World
struct WorldValues
{
	VkDeviceAddress m_tree;				// 0: there is nothing
	VkDeviceAddress m_vertices, m_indices, m_triangleMaterials, m_materials, m_pictures;
	uint32_t m_firstOpen;				// the triangles from here on have holes, or are mixed with what is behind them
	uint32_t m_unused;					// C++ fills up to 8 bytes, GLSL does not
};

struct PathWorld
{
	void Take(PathMesh *mesh);
	void SetTextures(IDirect3DBaseTexture9 *const *textures, int count);
	// Between pictures. Copies and builds what is new
	WorldValues Update(VkCommandBuffer commands);
	void Close();

private:
	void Clear();
	bool BuildTrack(VkCommandBuffer commands);
	bool BuildPictures(VkCommandBuffer commands);
	void BuildScene(VkCommandBuffer commands);

	PathMesh m_mesh;			// until it is on the card, then only the materials
	std::vector<IDirect3DBaseTexture9 *> m_textures;
	bool m_isNew = false;
	uint32_t m_firstOpen = 0;
	Buffer m_vertices, m_indices, m_triangleMaterials, m_pictures, m_sceneWork;
	RayTree m_track, m_leaves, m_scene;
};

#endif
