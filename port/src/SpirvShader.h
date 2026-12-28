// Writes SPIR-V from the instructions of a shader, for the GPU interface of SDL: positions as in Direct3D, the textures of the pixels in set 2, constants in the
// sets 1 (vertices) and 3 (pixels). A block of constants starts with four numbers for the port, 1 / width and 1 / height of the target for the vertices.
#ifndef PORT_SPIRVSHADER_H
#define PORT_SPIRVSHADER_H

#include <vector>
#include "GlShader.h"
#include "shadows.h"

struct SpirvShader
{
	std::vector<unsigned int> m_words;
	unsigned int m_inputs = 0;		// a bit for each ShaderInput that is read, its number is the location
	int m_numSamplers = 0;			// the highest that is read and one more
	int m_numConstants = 0;			// without the four numbers of the port
	int m_numBlocks = 1;
};
SpirvShader WriteSpirvVertexShader(const ShaderCode &code);
// The vertices are on the screen already, in pixels
SpirvShader WriteSpirvScreenVertexShader();
// cubes: a bit for each texture that is a cube. function (D3DCMPFUNC, 8 without a test) and reference (0 to 255) are the alpha test. They are part of the shader, as
// some cards leave out hidden pixels early only without a test, and read constants from memory for every pixel
// receiver: a ShadowReceiver. All but SHADOWS_NONE and SHADOWS_SOFT read GpuShadowValues from a second block, all maps in one picture from texture SHADOW_SAMPLER and
// the strength of the sun from the one after it, then come the maps of the player (TextureMaps), a black texture where there are none
// With mirror and a material that does, the surroundings follow as a cube
enum { SHADOW_SAMPLER = NUM_SAMPLERS, MAPS_SAMPLER = NUM_SAMPLERS + 2, NUM_RECEIVER_SAMPLERS, SURROUNDINGS_SAMPLER = NUM_RECEIVER_SAMPLERS, SCREEN_SAMPLER /* the movement, then the last picture */, NUM_SURFACE_SAMPLERS = SCREEN_SAMPLER + 2, DEPTH_SAMPLER = NUM_SURFACE_SAMPLERS, NUM_WATER_SAMPLERS };
struct GpuShadowValues
{
	ShadowValues m_values;
	float m_tiles[NUM_SHADOW_MAPS][4];		// where each map is in the picture: left, top, width and height, all as parts of it
	float m_point[4];						// 1 / width and 1 / height of the picture
};
SpirvShader WriteSpirvPixelShader(const ShaderCode &code, unsigned int cubes, int function, int reference, int receiver = 0, bool relief = false, int material = 0, bool mirror = false);

#endif
