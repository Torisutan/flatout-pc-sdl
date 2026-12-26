// Shaders of the versions vs.1.1 and ps.1.1 as instructions, read from the assembly text in the effect files. Every backend makes
// from them what its hardware understands: GlShader.cpp writes GLSL, a console could fill the stages of its texture unit.
#ifndef PORT_SHADERCODE_H
#define PORT_SHADERCODE_H

#include <string>
#include <vector>

enum ShaderOp
{
	OP_MOV, OP_ADD, OP_SUB, OP_MUL, OP_MAD, OP_DP3, OP_DP4, OP_MIN, OP_MAX, OP_SLT, OP_SGE, OP_RCP, OP_RSQ,
	OP_LRP,
	OP_TEX		// fetches the texture with the number of the target register
};

enum ShaderFile
{
	FILE_TEMP,		// r
	FILE_INPUT,		// v: a value of the vertex (by ShaderInput), in a pixel shader one of the two colors
	FILE_CONSTANT,	// c
	FILE_ADDRESS,	// a0
	FILE_TEXTURE,	// t: coordinates before OP_TEX, then the color
	FILE_POSITION,	// oPos
	FILE_COLOR,		// oD
	FILE_COORDINATE	// oT
};

enum ShaderInput { INPUT_POSITION, INPUT_NORMAL, INPUT_COLOR, INPUT_TEXCOORD0, INPUT_TEXCOORD1, NUM_INPUTS };

enum ShaderModifier { MODIFIER_NONE, MODIFIER_BIAS, MODIFIER_BX2, MODIFIER_INVERT };	// x, x - 0.5, 2 * (x - 0.5), 1 - x

struct ShaderSource
{
	ShaderFile m_file = FILE_TEMP;
	int m_index = 0;
	bool m_relative = false;	// the index is added to a0.x
	bool m_negative = false;
	ShaderModifier m_modifier = MODIFIER_NONE;
	unsigned char m_swizzle[4] = { 0, 1, 2, 3 };
};

struct ShaderInstruction
{
	ShaderOp m_op = OP_MOV;
	int m_shift = 0;			// the result is multiplied with 2 to the power of this
	bool m_saturate = false;	// and then cut to 0 to 1
	bool m_paired = false;		// runs at the same time as the one before it: reads what was there before both
	ShaderFile m_file = FILE_TEMP;
	int m_index = 0;
	int m_mask = 15;			// 1 x, 2 y, 4 z, 8 w
	int m_numSources = 0;
	ShaderSource m_sources[3];
};

struct ShaderCode
{
	bool m_pixel = false;
	std::vector<ShaderInstruction> m_instructions;

	// false: error has the reason
	bool Parse(const std::string &text, std::string &error);
};

#endif
