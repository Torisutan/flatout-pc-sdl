// The world of the path tracer on the card: the triangles, their materials, and the trees that find what a ray hits
#ifndef PORT_PATHWORLD_H
#define PORT_PATHWORLD_H

#include <array>
#include <cstddef>
#include <unordered_map>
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

// In path.glsl it is Material
struct WorldMaterial
{
	uint32_t m_slot, m_damagedSlot, m_flags;		// the second one is 0 when nothing can happen to it, and the light map for the ground
	float m_cut;
	uint32_t m_mapSlot;			// normals and roughness from the player, or 0
	float m_roughness, m_reflectance, m_metal;	// as in materials.h. metal: how much of it is bare
};
// In path.glsl it is World
struct WorldValues
{
	VkDeviceAddress m_tree;				// 0: there is nothing
	VkDeviceAddress m_things, m_materials, m_pictures, m_ground, m_lamps, m_glows, m_glowTree, m_litGlows;	// the last one: the glows again, in the memory of the card and with the light on smoke, from the pass SMOKE
	uint32_t m_numLamps, m_numGlows, m_hasSmoke, m_unused;
};
static_assert(sizeof(WorldValues) == 9 * sizeof(VkDeviceAddress) + 4 * sizeof(uint32_t), "a gap that GLSL does not have: the card reads wrong addresses and hangs");

// In path.glsl it is Glow: PathGlow with the place of the texture
struct WorldGlow
{
	float m_glow[offsetof(PathGlow, m_flags) / sizeof(float)];
	uint32_t m_flags, m_slot;
};

// In path.glsl it is Ground
struct GroundValues
{
	float m_sky[4];
	float m_sun[PathGround::SIZE * PathGround::SIZE][4];
};
// In path.glsl it is Sky: PathSky with the places of the textures
struct SkyValues
{
	float m_sky[(offsetof(PathSky, m_waterColor) + sizeof(PathSky::m_waterColor)) / sizeof(float)];		// not up to the textures: there may be a gap before pointers
	uint32_t m_slots[3];
	float m_sunLight[3], m_skyLight, m_exposure;
};

// The track, or the shape of a thing that moves
struct RayModel
{
	// Copies the triangles, also a second time. The tree comes after it
	bool Copy(VkCommandBuffer commands, const PathMesh &mesh);
	void Destroy();

	Buffer m_triangles;					// vertices, indices and materials
	Buffer m_trianglesBefore;			// of what bends, as it was in the last picture
	VkDeviceAddress m_verticesBefore = 0;	// 0: nothing has bent
	VkDeviceAddress m_vertices = 0, m_indices = 0, m_triangleMaterials = 0;
	uint32_t m_numTriangles = 0, m_numVertices = 0;
	uint32_t m_firstOpen = 0;			// the triangles from here on have holes, or are mixed with what is behind them
	RayTree m_tree;
};

struct PathWorld
{
	void Take(PathMesh *mesh);
	void SetTextures(IDirect3DBaseTexture9 *const *textures, int count);
	void SetGround(const PathGround &ground);
	void SetSky(const PathSky &sky);
	bool HasHaze() const { return m_sky.m_haze > 0.0f; }
	SkyValues GetSky() const;
	int AddModel(PathMesh *mesh);
	void ChangeModel(int number, PathMesh *mesh);
	void RemoveModel(int number);
	void AddThing(const PathThing &thing);
	void ClearThings();
	void SetGlows(const PathGlow *glows, int count);
	void SetLamps(const PathLamp *lamps, int count) { m_lamps.assign(lamps, lamps + count); }
	void SetCameras(std::vector<std::array<float, 3>> &&places) { m_cameras = std::move(places); }		// at most 4
	// Between pictures. Copies and builds what is new. hasChanged: it is not the same world as the last time
	WorldValues Update(VkCommandBuffer commands, bool &hasChanged);
	void Close();

	typedef float Four __attribute__((vector_size(16)));
	struct Leaves		// four of them
	{
		Four m_place[3], m_halfWidth, m_halfHeight;
	};
	enum { LEAF_ROOM = 64 };		// numbers for four of them: corners with one that says nothing

private:
	struct Model : RayModel
	{
		PathMesh m_mesh;		// until it is on the card, then only the materials
		bool m_isNew = true;
	};
	struct Thing
	{
		const void *m_object;
		int m_model;
		float m_place[4][3];
		unsigned int m_hiddenFrom;
		uint32_t m_firstMaterial;
		float m_dirt[3][4];
	};
	void Clear();
	bool BuildPictures(VkCommandBuffer commands);
	bool BuildLeaves(VkCommandBuffer commands, VkDeviceAddress corners, bool isForCamera, RayTree &tree, Buffer &work);
	void TurnLeaves(VkCommandBuffer commands);
	bool BuildGlows(VkCommandBuffer commands);
	VkDeviceAddress BuildScene(VkCommandBuffer commands);		// the values of the things

	PathMesh m_mesh;			// until it is on the card, then only the materials
	std::vector<IDirect3DBaseTexture9 *> m_textures;
	PathSky m_sky = {};
	std::vector<PathLamp> m_lamps, m_lastLamps;
	std::vector<PathGlow> m_glows, m_lastGlows;
	IDirect3DBaseTexture9 *m_lightMap = NULL;
	std::vector<GroundValues> m_newGround;		// one, or none when the card has it
	Buffer m_ground;
	bool m_isNew = false;
	RayModel m_track;
	Buffer m_pictures, m_modelWork, m_sceneWork, m_glowWork, m_glowSceneWork, m_litGlows;
	enum { NUM_LEAF_SETS = 3 };
	std::vector<Leaves> m_leafPlaces;
	uint32_t m_numLeaves = 0;
	std::vector<std::array<float, 3>> m_cameras;
	float m_leafSun[3];				// for which the sets were made
	Buffer m_leafIndices, m_cameraLeavesWork[4];
	RayTree m_leaves[NUM_LEAF_SETS], m_cameraLeaves[4];		// the first ones with all of the track: several large trees in the same place cost rays more than one
	RayTree m_scene, m_glowTree, m_glowScene;
	std::unordered_map<int, Model> m_models;
	int m_lastModel = 0;
	std::vector<Thing> m_things, m_lastThings, m_thingsBefore;		// those of the picture before, last: of the one since which nothing moves
	std::vector<WorldMaterial> m_materials, m_lastMaterials;
	std::vector<PathMaterial> m_thingMaterials;		// of all things, one after the other
	std::vector<IDirect3DBaseTexture9 *> m_thingTextures;		// two for each, the second one is that of damaged paint
};

#endif
