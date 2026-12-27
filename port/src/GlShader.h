// Writes GLSL from the instructions of a shader. The text fits OpenGL 3.1 and OpenGL ES 3.0.
#ifndef PORT_GLSHADER_H
#define PORT_GLSHADER_H

#include <string>
#include "ShaderCode.h"

enum { NUM_VERTEX_CONSTANTS = 168, NUM_PIXEL_CONSTANTS = 8, NUM_SAMPLERS = 4 };

// The highest constant that the shader reads and one more
int CountConstants(const ShaderCode &code);
// The instructions alone, one a line
std::string WriteShaderBody(const ShaderCode &code, unsigned int cubes);
std::string WriteVertexShader(const ShaderCode &code);
// The vertices are on the screen already, in pixels
std::string WriteScreenVertexShader();
// Surfaces with depth: the brighter a place of the texture, the higher. Which texture that is, -1 without: only for SHADOWS_PAINTED, not for leaves and fences, which have the alpha test.
// Everything else comes from the place of the pixels in the world, so the meshes need no normals and no tangents. Heights in meters, of all that is between black and white
int GetReliefTexture(const ShaderCode &code, unsigned int cubes, bool alphaTest, int receiver);
const float RELIEF_BUMPS = 0.02f, RELIEF_SHIFT = 0.03f, RELIEF_END = 60.0f;
// Of OPTION_MATERIALS, 0 without it, otherwise 1 + SurfaceMaterial: how the surface shines for this shader and receiver
enum SurfaceShine
{
	SHINE_NONE,
	SHINE_FLAT,		// ground and walls: the normal comes from GetReliefTexture
	SHINE_ROUND,	// loose things: the normal is the coordinate 1
	SHINE_PAINT		// cars: the alpha of texture 0 says how polished the paint is
};
SurfaceShine GetShine(const ShaderCode &code, unsigned int cubes, bool alphaTest, int receiver, int material);
inline int GetMaterialTexture(int receiver) { return receiver == 1 ? 1 : 0; }		// SHADOWS_GROUND (surfaces.glsl) has the light map in texture 0
const float PAINT_BLUR = 4.0f, PAINT_COAT = 0.05f, MIRROR_BLUR = 5.0f, MAX_SHINE = 8.0f;
// cubes: a bit for each texture that is a cube. Without the alpha test the card can leave out hidden pixels before it calculates them
// receiver: a ShadowReceiver
std::string WritePixelShader(const ShaderCode &code, unsigned int cubes, bool alphaTest, int receiver = 0, bool relief = false, int material = 0, bool mirror = false);

#endif
