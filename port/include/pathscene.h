#ifndef PORT_INCLUDE_PATHSCENE_H
#define PORT_INCLUDE_PATHSCENE_H

#include <d3d9.h>
#include <vector>

// The world for the path tracer (IDirect3DDevice9::HasOwnWorld): it follows rays through the triangles of the game and does not draw its calls. port/game/PathScene.cpp collects them.
struct PathVertex
{
	float m_place[3];
	float m_uv[2];
	unsigned int m_normal;		// of what is round, PackNormal in PathScene.cpp. 0: it is that of the triangle
	unsigned int m_color;		// as in Direct3D. The alpha of a car says how much of its paint is damaged. Ground: its place in the light map, 16 bits for u and v
};
struct PathMaterial
{
	enum { TWO_SIDES = 1, MIXED = 2, CLAMPED_U = 4, CLAMPED_V = 8, LEAVES = 16, GROUND = 32, PAINT = 256, GLASS = 512, SHINES = 1024, WATER = 2048, COLORED = 4096, MARK = 8192, ICE = 16384, WIRES = 262144 };		// mixed: the alpha says how much of it is there. Leaves: many small ones in all directions. Ground: its colour is in the light map. Paint: the alpha says how polished it is. Glass: how dirty. Shines: the glass of a lamp that is on. Water: its texture has the normals of waves, see PathSky. Colored: PathVertex::m_color instead of a texture. Mark: lies on the ground as paint, only cameras see it. Wires: a fence of wires, which are thinner than a pixel
	enum { SHARD_ALPHA = 31 };		// of what is colored and glass, out of 255. The same in path.glsl
	unsigned int m_flags;
	float m_cut;			// where its alpha is not more than this, there is a hole. Less than 0: it has none
};
// A bunch of leaves, or a whole tree far away: a picture that turns to whoever looks, so it turns to each ray
struct PathPicture
{
	float m_place[3];		// the middle
	float m_halfWidth, m_halfHeight;
	float m_uv[4];			// left, top, right, bottom
	unsigned int m_material;
};
struct PathMesh
{
	PathMesh() : m_isBent(false) {}

	std::vector<PathVertex> m_vertices;
	std::vector<unsigned int> m_indices;			// three for each triangle, seen from the side where they go around with the clock
	std::vector<unsigned short> m_triangleMaterials;
	std::vector<PathPicture> m_pictures;
	bool m_isBent;			// comes anew with nearly each picture, so its tree has to be built fast
	std::vector<PathMaterial> m_materials;			// their textures come with each view, as the game makes them later: IDirect3DDevice9::SetTrackTextures
};
// Something that moves, in one picture
struct PathThing
{
	const void *m_object;				// the same in each picture, only compared
	int m_model;						// of IDirect3DDevice9::AddModel
	float m_place[4][3];				// where its x, y and z go, and its middle
	enum { ONLY_CAMERAS = 0x80 };
	unsigned int m_hiddenFrom;			// a bit for each view, for a camera that sits in it, or ONLY_CAMERAS: from the light
	const PathMaterial *m_materials;	// as many as the model has. They may change at any time
	IDirect3DBaseTexture9 *const *m_textures;
	IDirect3DBaseTexture9 *const *m_damagedTextures;	// NULL for what has only one
	const float (*m_dirt)[4];			// three, as dirt.h has them, or NULL when it is clean
};
// From where a viewport sees the world. A point of the picture is in the direction m_corner + m_right * x + m_down * y, both from 0 to 1
struct PathView
{
	float m_place[3], m_corner[3], m_right[3], m_down[3];
	float m_near;			// nothing is seen before m_near times this
};

// The light map is the colour of the ground, painted as it looks under the sun and the sky of the track. Its alpha says how much of the sun gets there
struct PathGround
{
	enum { SIZE = 64 };
	IDirect3DBaseTexture9 *m_lightMap;
	float m_sky[3];					// something white in the shade, as a number
	const float (*m_sun)[4];		// for SIZE x SIZE places of the light map how much brighter it is painted in the sun, less one
};
// The sun, and what SkyDome draws. The numbers are those of the game, not yet light
struct PathSky
{
	enum { GRADIENT_SIZE = 64 };
	float m_toSun[3], m_sunColor[3], m_sunIntensity;
	float m_domeAmbient;
	float m_gradient[GRADIENT_SIZE][3];		// from the top down to the horizon
	// Two layers of clouds, the first one m_cloudVolume higher. The middle is m_cloudAltitude above the camera, from there they sink by m_cloudSlope with each meter
	float m_cloudAltitude, m_cloudVolume, m_cloudSlope, m_cloudSize;		// 0: there are none
	float m_cloudTiling, m_cloudAmbient, m_cloudWind;
	float m_horizonRadius, m_horizonBottom, m_horizonHeight;		// 0: there is none
	float m_rain;			// 0: it does not rain, else 1 and more: seconds that go on, for the rings in the puddles
	float m_puddles[4];		// PortGetPuddles in weather.h
	float m_haze;			// 0: clear air, 1: one sees the way of the sun through it (OPTION_AIR)
	float m_waves[2][4];		// two layers of waves on all water: how often the texture is there in each meter along x and z, and how far it has moved
	float m_waterColor[3];		// where it is deep
	IDirect3DBaseTexture9 *m_textures[3];		// of the layers and of the horizon
};

// What shines beside the sun and the sky (OPTION_LAMPS)
struct PathLamp
{
	float m_place[3];
	float m_reach;			// meters, no light gets further
	float m_direction[3];	// where it shines to
	float m_cone;			// 1, or 0 to all sides
	float m_color[3];		// one meter away, in the numbers of a picture that is as bright as it should be
	float m_size;			// half of its width. A large one has soft shadows
	float m_housing;		// what is closer to it than that throws no shadow
};

// A picture that only adds light to what is behind it: the shine of a lamp. Not the light that falls on things, that is a PathLamp
struct PathGlow
{
	enum { TURNS = 1, STREAK = 2, PARTICLE = 4, COVERS = 8, ROUND = 16 };	// to whoever looks, or only around m_right. Particle: it shines to all sides, and its alpha counts. Covers: smoke, dust and drops, which hide what is behind them and shine only in the light that falls on them. m_color is how much of it they give back, and m_least how thick they are. Round: a soft disc without a texture
	float m_place[3];
	float m_right[3], m_up[3];	// from the middle to its edges. When it turns they are as whoever looks sees them, x is to the right and y up. Streak: only m_up[0], half of its width
	float m_direction[3];		// where it shines to
	float m_color[3];			// 1: as bright as white paper
	float m_uv[4];				// at the edge against m_right and that against m_up, then at the two others
	float m_least, m_sharpness;	// from the side, and how fast it gets less towards there. From behind there is nothing
	unsigned int m_flags;
	IDirect3DBaseTexture9 *m_texture;
};

// Things that stand still tremble by a hundredth of a millimeter, as the simulation goes on. Nobody sees half of one
inline bool IsStill(const float *now, const float *before, size_t count)
{
	for (size_t i = 0; i < count; i++)
	{
		const float moved = now[i] - before[i];
		if (!(moved < 0.0005f && moved > -0.0005f))
			return false;
	}
	return true;
}

class ActiveNodes;
class Car;
class CameraView;
class Model;
class TrackObjects;
struct DrawCall;
struct ModelBuffer;
struct PlantSettings;
void PortTakeTrack(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers);		// when all of it is loaded but the grass
void PortTakePlants(const PlantSettings &settings, int numPlants);		// always comes after it
void PortForgetTrack(const TrackObjects *objects);
void PortTakeThings(const ActiveNodes *nodes, Car *const *insideCars, CameraView *const *views, int numViews);		// once for each picture. insideCars: in which the camera of a view sits, or NULL
void PortForgetModel(const Model *model);
void PortChangeShape(const DrawCall *shape);		// a part of a model has got a dent, or is whole again
void PortTakeView(const CameraView *view, int time);		// after SetViewport, once for each picture. time: as for Scene::DrawSky

#endif
