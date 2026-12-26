// Writes SPIR-V from the instructions of a shader, for the GPU interface of SDL: positions as in Direct3D, the textures of the pixels in set 2, constants in the
// sets 1 (vertices) and 3 (pixels). A block of constants starts with four numbers for the port, 1 / width and 1 / height of the target for the vertices.
#ifndef PORT_SPIRVSHADER_H
#define PORT_SPIRVSHADER_H

#include <vector>
#include "GlShader.h"

struct SpirvShader
{
	std::vector<unsigned int> m_words;
	unsigned int m_inputs = 0;		// a bit for each ShaderInput that is read, its number is the location
	int m_numSamplers = 0;			// the highest that is read and one more
	int m_numConstants = 0;			// without the four numbers of the port
};
SpirvShader WriteSpirvVertexShader(const ShaderCode &code);
// The vertices are on the screen already, in pixels
SpirvShader WriteSpirvScreenVertexShader();
// cubes: a bit for each texture that is a cube. function (D3DCMPFUNC, 8 without a test) and reference (0 to 255) are the alpha test. They are part of the shader, as
// some cards leave out hidden pixels early only without a test, and read constants from memory for every pixel
SpirvShader WriteSpirvPixelShader(const ShaderCode &code, unsigned int cubes, int function, int reference);

#endif
