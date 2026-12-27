// The shaders of surfaces.glsl, which take the place of the translated ones where an option changes a surface.
#ifndef PORT_SURFACES_H
#define PORT_SURFACES_H

#include <string>
#include <vector>
#include "ShaderCode.h"

enum SurfaceKind { SURFACE_GROUND, SURFACE_PAINTED, NUM_SURFACES };
// In the order of the numbers in surfaces.glsl
struct SurfaceSettings
{
	int m_glare, m_hasBumps, m_shines;
	float m_bumps, m_shift, m_roughness, m_reflectance, m_edge, m_mirror;
};
struct Surface
{
	SurfaceKind m_kind;
	bool m_mirrors;		// reads the surroundings
	SurfaceSettings m_settings;
};
// False: the translated shader is needed. The arguments are those of WritePixelShader
bool FindSurface(const ShaderCode &code, unsigned int cubes, bool alphaTest, int receiver, bool relief, int material, bool mirror, Surface &surface);
std::string WriteSurfaceShader(const Surface &surface);
std::vector<unsigned int> MakeSpirvSurface(const Surface &surface);

#endif
