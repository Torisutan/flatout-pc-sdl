// Writes GLSL from the instructions of a shader. The text fits OpenGL 3.1 and OpenGL ES 3.0.
#ifndef PORT_GLSHADER_H
#define PORT_GLSHADER_H

#include <string>
#include "ShaderCode.h"

enum { NUM_VERTEX_CONSTANTS = 168, NUM_PIXEL_CONSTANTS = 11, NUM_SAMPLERS = 4 };

// The highest constant that the shader reads and one more
bool PassesNormals(const ShaderCode &code);		// a vertex shader without normals gives those of normals.h to coordinate 3
int CountConstants(const ShaderCode &code);
// The instructions alone, one a line
std::string WriteShaderBody(const ShaderCode &code, unsigned int cubes);
std::string WriteVertexShader(const ShaderCode &code);
// The vertices are on the screen already, in pixels
std::string WriteScreenVertexShader();
inline int GetMaterialTexture(int receiver) { return receiver == 1 ? 1 : 0; }		// SHADOWS_GROUND (surfaces.glsl) has the light map in texture 0
// cubes: a bit for each texture that is a cube. Without the alpha test the card can leave out hidden pixels before it calculates them
// receiver: a ShadowReceiver
std::string WritePixelShader(const ShaderCode &code, unsigned int cubes, bool alphaTest, int receiver = 0, bool relief = false, int material = 0, bool mirror = false);

#endif
