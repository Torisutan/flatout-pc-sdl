#include "GlShader.h"
#include "Surfaces.h"
#include "shadows.h"

static std::string GetName(bool pixel, ShaderFile file, int index, bool relative = false)
{
	std::string number = std::to_string(index);
	switch (file)
	{
	case FILE_TEMP: return "r" + number;
	case FILE_INPUT: return "v" + number;
	case FILE_CONSTANT: return (pixel ? "pc[" : "vc[") + (relative ? "a0 + " + number : number) + "]";
	case FILE_TEXTURE: return "t" + number;
	case FILE_POSITION: return "oPos";
	case FILE_COLOR: return "oD" + number;
	case FILE_COORDINATE: return "oT" + number;
	default: return "a0";
	}
}

static const char *s_components = "xyzw";

static std::string WriteSource(bool pixel, const ShaderSource &source)
{
	std::string text = GetName(pixel, source.m_file, source.m_index, source.m_relative);
	std::string swizzle;
	for (unsigned char component : source.m_swizzle)
		swizzle += s_components[component];
	if (swizzle != "xyzw")
		text += "." + swizzle;
	if (source.m_modifier == MODIFIER_BIAS)
		text = "(" + text + " - 0.5)";
	else if (source.m_modifier == MODIFIER_BX2)
		text = "(" + text + " * 2.0 - 1.0)";
	else if (source.m_modifier == MODIFIER_INVERT)
		text = "(1.0 - " + text + ")";
	return source.m_negative ? "(-" + text + ")" : text;
}

static std::string WriteValue(bool pixel, const ShaderInstruction &instruction)
{
	std::string s[3];
	for (int i = 0; i < instruction.m_numSources; i++)
		s[i] = WriteSource(pixel, instruction.m_sources[i]);
	std::string value;
	switch (instruction.m_op)
	{
	case OP_MOV: value = s[0]; break;
	case OP_ADD: value = s[0] + " + " + s[1]; break;
	case OP_SUB: value = s[0] + " - " + s[1]; break;
	case OP_MUL: value = s[0] + " * " + s[1]; break;
	case OP_MAD: value = s[0] + " * " + s[1] + " + " + s[2]; break;
	case OP_DP3: value = "vec4(dot(" + s[0] + ".xyz, " + s[1] + ".xyz))"; break;
	case OP_DP4: value = "vec4(dot(" + s[0] + ", " + s[1] + "))"; break;
	case OP_MIN: value = "min(" + s[0] + ", " + s[1] + ")"; break;
	case OP_MAX: value = "max(" + s[0] + ", " + s[1] + ")"; break;
	case OP_SLT: value = "vec4(lessThan(" + s[0] + ", " + s[1] + "))"; break;
	case OP_SGE: value = "vec4(greaterThanEqual(" + s[0] + ", " + s[1] + "))"; break;
	case OP_RCP: value = "vec4(1.0 / " + s[0] + ".x)"; break;
	case OP_RSQ: value = "vec4(inversesqrt(max(abs(" + s[0] + ".x), 1e-30)))"; break;
	case OP_LRP: value = s[0] + " * (" + s[1] + " - " + s[2] + ") + " + s[2]; break;
	case OP_TEX: value = "texture(s" + std::to_string(instruction.m_index) + ", t" + std::to_string(instruction.m_index) + "_GET)"; break;
	}
	if (instruction.m_shift)
		value = "(" + value + ") * " + (instruction.m_shift == 1 ? "2.0" : instruction.m_shift == 2 ? "4.0" : "0.5");
	if (instruction.m_saturate)
		value = "clamp(" + value + ", 0.0, 1.0)";
	return value;
}

std::string WriteShaderBody(const ShaderCode &code, unsigned int cubes)
{
	std::string text;
	for (size_t i = 0; i < code.m_instructions.size(); i++)
	{
		const ShaderInstruction &instruction = code.m_instructions[i];
		std::string mask;
		for (int c = 0; c < 4; c++)
		{
			if (instruction.m_mask & 1 << c)
				mask += s_components[c];
		}
		std::string value = WriteValue(code.m_pixel, instruction);
		size_t get = value.find("_GET");
		if (get != std::string::npos)
			value.replace(get, 4, cubes & 1 << instruction.m_index ? ".xyz" : ".xy");
		if (instruction.m_file == FILE_ADDRESS)
		{
			text += "\ta0 = int(floor((" + value + ").x));\n";
			continue;
		}
		// Of a pair, both values are there before the first is written
		bool pairStart = i + 1 < code.m_instructions.size() && code.m_instructions[i + 1].m_paired;
		std::string name = GetName(code.m_pixel, instruction.m_file, instruction.m_index);
		if (pairStart)
		{
			text += "\tpairA = " + value + ";\n";
			continue;
		}
		if (instruction.m_paired && i)
		{
			const ShaderInstruction &first = code.m_instructions[i - 1];
			std::string firstMask;
			for (int c = 0; c < 4; c++)
			{
				if (first.m_mask & 1 << c)
					firstMask += s_components[c];
			}
			text += "\tpairB = " + value + ";\n\t" + GetName(code.m_pixel, first.m_file, first.m_index) + "." + firstMask + " = pairA." + firstMask + ";\n\t" + name + "." + mask + " = pairB." + mask + ";\n";
			continue;
		}
		text += "\t" + name + "." + mask + " = (" + value + ")." + mask + ";\n";
	}
	return text;
}

bool PassesNormals(const ShaderCode &code)
{
	for (const ShaderInstruction &instruction : code.m_instructions)
	{
		if (instruction.m_file == FILE_COORDINATE && instruction.m_index == 3)
			return false;
		for (int i = 0; i < instruction.m_numSources; i++)
		{
			if (instruction.m_sources[i].m_file == FILE_INPUT && instruction.m_sources[i].m_index == INPUT_NORMAL)
				return false;
		}
	}
	return true;
}

int CountConstants(const ShaderCode &code)
{
	int count = 1;
	for (const ShaderInstruction &instruction : code.m_instructions)
	{
		for (int i = 0; i < instruction.m_numSources; i++)
		{
			const ShaderSource &source = instruction.m_sources[i];
			if (source.m_relative)
				return NUM_VERTEX_CONSTANTS;
			if (source.m_file == FILE_CONSTANT && source.m_index >= count)
				count = source.m_index + 1;
		}
	}
	return count;
}

// oPos goes from -1 to 1 with 0 to 1 for the depth. Pictures stand upside down in OpenGL, so that the first row in memory is the upper one
// as in Direct3D, and the middle of a pixel is at a half instead of a whole number.
static const char *s_vertexEnd =
	"	gl_Position = vec4(oPos.x + pixel.x * oPos.w, -oPos.y + pixel.y * oPos.w, oPos.z * 2.0 - oPos.w, oPos.w);\n"
	"	d0 = clamp(oD0, 0.0, 1.0);\n	d1 = clamp(oD1, 0.0, 1.0);\n	c0t = oT0;\n	c1t = oT1;\n	c2t = oT2;\n	c3t = oT3;\n}\n";
static const char *s_vertexStart =
	"in vec4 v0;\nin vec4 v1;\nin vec4 v2bgra;\nin vec4 v3;\nin vec4 v4;\n"
	"out vec4 d0;\nout vec4 d1;\nout vec4 c0t;\nout vec4 c1t;\nout vec4 c2t;\nout vec4 c3t;\nuniform vec2 pixel;\n";
static const char *s_outputs =
	"	vec4 oPos = vec4(0.0), oD0 = vec4(1.0), oD1 = vec4(0.0);\n	vec4 oT0 = vec4(0.0), oT1 = vec4(0.0), oT2 = vec4(0.0), oT3 = vec4(0.0);\n";

std::string WriteVertexShader(const ShaderCode &code)
{
	std::string text = s_vertexStart;
	text += "uniform vec4 vc[" + std::to_string(CountConstants(code)) + "];\nvoid main()\n{\n	vec4 v2 = v2bgra.zyxw;\n	int a0 = 0;\n";
	text += s_outputs;
	for (int i = 0; i < 12; i++)
		text += "	vec4 r" + std::to_string(i) + " = vec4(0.0);\n";
	return text + WriteShaderBody(code, 0) + (PassesNormals(code) ? "	oT3 = vec4(v1.xyz, 0.0);\n" : "") + s_vertexEnd;
}

std::string WriteScreenVertexShader()
{
	std::string text = s_vertexStart;
	return text + "void main()\n{\n" + s_outputs
		+ "	float w = 1.0 / v0.w;\n	oPos = vec4((v0.x * pixel.x * 2.0 - 1.0) * w, (1.0 - v0.y * pixel.y * 2.0) * w, v0.z * w, w);\n	oD0 = v2bgra.zyxw;\n	oT0 = v3;\n	oT1 = v4;\n" + s_vertexEnd;
}

// From 1/32 to 31/32, another one for each pixel of 4 x 4
static const char *s_order =
	"float GetOrder()\n{\n	vec2 p = mod(floor(gl_FragCoord.xy), 4.0), q = floor(p * 0.5);\n	p = mod(p, 2.0);\n"
	"	return (4.0 * (2.0 * abs(p.x - p.y) + p.y) + 2.0 * abs(q.x - q.y) + q.y + 0.5) / 16.0;\n}\n";

std::string WritePixelShader(const ShaderCode &code, unsigned int cubes, bool alphaTest, int receiver, bool relief, int material, bool mirror)
{
	Surface own;
	if (FindSurface(code, cubes, alphaTest, receiver, relief, material, mirror, own))
		return WriteSurfaceShader(own);
	if (receiver < SHADOWS_EDGES)		// nothing that the options change, or FindSurface has said that it does not know it
		receiver = SHADOWS_NONE;
	std::string text = "in vec4 d0;\nin vec4 d1;\nin vec4 c0t;\nin vec4 c1t;\nin vec4 c2t;\nin vec4 c3t;\nout vec4 color;\nuniform vec4 pc[8];\nuniform int alphaFunction;\nuniform float alphaReference;\n";
	for (int i = 0; i < NUM_SAMPLERS; i++)
		text += std::string("uniform ") + (cubes & 1 << i ? "samplerCube" : "sampler2D") + " s" + std::to_string(i) + ";\n";
	if (receiver)
		text += s_order;
	if (HasSoftEdges(receiver))
		text += "layout(std140) uniform Occlusion\n{\n	vec4 volume;\n	vec4 area;\n	vec4 look;\n	vec4 scale;\n};\nuniform sampler2D depths;\n";
	text += "void main()\n{\n	vec4 v0 = d0, v1 = d1, t0 = c0t, t1 = c1t, t2 = c2t, t3 = c3t;\n	vec4 r0 = vec4(0.0), r1 = vec4(0.0), pairA, pairB;\n";
	text += WriteShaderBody(code, cubes);
	// The alpha test compares the 8 bits that the picture gets
	if (alphaTest)
		text += "	float a = floor(clamp(r0.w, 0.0, 1.0) * 255.0 + 0.5);\n"
			"	if (alphaFunction != 8 && !(alphaFunction == 5 ? a > alphaReference : alphaFunction == 7 ? a >= alphaReference : alphaFunction == 2 ? a < alphaReference\n"
			"		: alphaFunction == 4 ? a <= alphaReference : alphaFunction == 3 ? a == alphaReference : alphaFunction == 6 ? a != alphaReference : false))\n		discard;\n";
	// Pictures that face the sun are equally deep everywhere, so each one gets a pattern of its own and several behind each other let less through than one
	if (receiver == SHADOWS_SOFT)
		text += "	if (r0.w <= fract(GetOrder() + fract(gl_FragCoord.z * 7919.0)))\n		discard;\n";
	else if (HasSoftEdges(receiver))
		text += "	r0.w *= clamp((volume.w / (texture(depths, gl_FragCoord.xy * scale.zw).x - volume.z) - 1.0 / gl_FragCoord.w) * scale.y, 0.0, 1.0);\n";
	if (receiver >= SHADOWS_SHINES)
		text += "	r0.xyz *= " + std::to_string(SHINING) + ";\n";
	// A picture of 8 bits a colour does the same by itself, one of 16 does not (glow.h)
	return text + "	color = vec4(clamp(r0.xyz, 0.0, 16.0), clamp(r0.w, 0.0, 1.0));\n}\n";
}
