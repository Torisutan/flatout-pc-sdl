// The shaders of surfaces.glsl, which take the place of the translated ones where an option changes a surface.
#ifndef PORT_SURFACES_H
#define PORT_SURFACES_H

#include <string>
#include <vector>
#include "ShaderCode.h"

enum SurfaceKind { SURFACE_GROUND, SURFACE_PAINTED, SURFACE_THING, SURFACE_PAINT, SURFACE_WATER, SURFACE_CLOUDS, SURFACE_GLASS, NUM_SURFACES };
// In the order of the numbers in surfaces.glsl
struct SurfaceSettings
{
	int m_glare, m_hasBumps, m_shines;
	float m_bumps, m_shift, m_roughness, m_reflectance, m_edge, m_mirror;
	int m_doubled, m_linear;
	int m_maps;					// 1: the player has normals for the texture, 2: roughness
	float m_grain;
	float m_deep;
	float m_rain;				// how much of a film of water stays on the ground in the rain, 0 without. On paint: 1 with drops
	float m_ruts;				// the depth in meters of the ruts of the wheels, 0 without
	int m_wetRuts;				// water stays in them, also when it does not rain
	int m_dirt;					// what belongs to a car gets dirty
	int m_ice;					// a frozen lake, one sees into it
	float m_contrast;			// how much height a difference in brightness makes, with m_deep
	int m_alphaFunction;		// these two only for Vulkan, OpenGL has them as uniforms
	float m_alphaReference;
};
struct Surface
{
	SurfaceKind m_kind;
	bool m_mirrors;		// reads the surroundings
	bool m_hasHoles;	// the alpha test, never together with the first
	SurfaceSettings m_settings;
};
extern bool g_linearLight;	// OPTION_LIGHT when the window opened
extern bool g_deepGround;	// OPTION_RELIEF 2, the same. Also walls and loose things
extern bool g_dirtyCars;	// OPTION_DIRT, the same
extern bool g_hasRuts;		// OPTION_RELIEF 3, the same
extern bool g_wetGround;	// OPTION_WEATHER 2, the same
// False: the translated shader is needed. The arguments are those of WritePixelShader. material: 0 without OPTION_MATERIALS, else 1 + m_material of the texture
bool FindSurface(const ShaderCode &code, unsigned int cubes, bool alphaTest, int receiver, bool relief, int material, bool mirror, Surface &surface);
std::string WriteSurfaceShader(const Surface &surface);
std::vector<unsigned int> MakeSpirvSurface(const Surface &surface);

#endif
