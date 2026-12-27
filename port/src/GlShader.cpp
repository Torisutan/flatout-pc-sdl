#include "GlShader.h"
#include "materials.h"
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

static std::string WriteBody(const ShaderCode &code, unsigned int cubes)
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
	return text + WriteBody(code, 0) + s_vertexEnd;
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
// Read at 4 x 4 points, because the pattern of SHADOWS_SOFT repeats after 4 and so disappears.
// The place of a pixel comes from where it is on the screen and how deep, so the vertex shaders stay as they are. y goes down as in Direct3D
static const char *s_shadowFunctions =
	"layout(std140) uniform Shadows\n{\n	mat4 camera;\n	mat4 toLight[6];\n	vec4 volume;\n	vec4 viewport;\n	vec4 sunlight;\n	vec4 light;\n	vec4 under;\n};\nuniform sampler2DArrayShadow shadowMaps;\nuniform sampler2D sunMap;\n"
	"float GetSun(vec3 place, int first, int count, float outside)\n{\n"
	// Every pixel changes to the next map a little earlier or later, otherwise the edge between a sharp and a coarse one can be seen
	"	float border = 0.99 - 0.2 * GetOrder();\n"
	"	for (int i = first; i < first + count; i++)\n	{\n"
	"		vec3 p = (toLight[i] * vec4(place, 1.0)).xyz;\n"
	"		if (max(abs(p.x), abs(p.y)) > border || p.z >= 1.0)\n			continue;\n"
	"		vec2 texel = 1.0 / vec2(textureSize(shadowMaps, 0).xy);\n"
	"		vec2 middle = vec2(0.5 + 0.5 * p.x, 0.5 - 0.5 * p.y) + 0.5 * texel;\n"
	"		float sum = 0.0;\n"
	"		for (float y = -1.5; y < 2.0; y += 1.0)\n			for (float x = -1.5; x < 2.0; x += 1.0)\n"
	"				sum += texture(shadowMaps, vec4(middle + vec2(x, y) * texel, float(i) + sunlight.w, p.z));\n"
	"		return sum / 16.0;\n	}\n	return outside;\n}\n"
	// How much light of the sky gets under cars and loose things. Each of the points asks for another height, so it goes over softly
	"float GetSky(vec3 place)\n{\n"
	"	vec3 p = (toLight[5] * vec4(place, 1.0)).xyz;\n"
	"	float edge = max(abs(p.x), abs(p.y)), sum = 0.0;\n"
	"	if (edge > 0.99)\n		return 1.0;\n"
	"	vec2 middle = vec2(0.5 + 0.5 * p.x, 0.5 - 0.5 * p.y);\n"
	"	for (int i = 0; i < 16; i++)\n	{\n"
	"		float height = (float((i * 7) % 16) + 0.5) / 16.0;\n"
	"		sum += texture(shadowMaps, vec4(middle + (vec2(float(i % 4), float(i / 4)) - 1.5) * under.x, 5.0 + sunlight.w, p.z + height * under.y));\n	}\n"
	"	return 1.0 - under.z * (1.0 - sum / 16.0) * clamp((0.99 - edge) * 10.0, 0.0, 1.0);\n}\n";
static const char *s_shadowStart =
	"	float depth = 1.0 / gl_FragCoord.w;\n"
	"	vec2 onScreen = (gl_FragCoord.xy - viewport.xy) * volume.zw * 2.0 - 1.0;\n"
	"	vec3 place = (camera * vec4(vec2(onScreen.x, -onScreen.y) * volume.xy * depth, depth, 1.0)).xyz;\n"
	"	float still = GetSun(place, 0, 3, painted), moving = GetSun(place, 3, 2, -1.0), far = clamp((depth - viewport.z) * viewport.w, 0.0, 1.0);\n";
// The largest map of the track has loose things too, where those of moving things end. What has its light in its colours has their shadows as well
static std::string GetShadowStart(int receiver)
{
	return std::string(s_shadowStart) + (receiver == SHADOWS_PAINTED ? "	moving = abs(moving);\n" : "	if (moving < 0.0)\n		moving = GetSun(place, 2, 1, 1.0);\n");
}

int GetReliefTexture(const ShaderCode &code, unsigned int cubes, bool alphaTest, int receiver)
{
	int texture = receiver == SHADOWS_GROUND ? 1 : 0;
	if (alphaTest || (receiver != SHADOWS_GROUND && receiver != SHADOWS_PAINTED) || cubes & 1 << texture)
		return -1;
	for (const ShaderInstruction &instruction : code.m_instructions)
	{
		if (instruction.m_op == OP_TEX && instruction.m_index == texture)
			return texture;
	}
	return -1;
}

SurfaceShine GetShine(const ShaderCode &code, unsigned int cubes, bool alphaTest, int receiver, int material)
{
	bool reads[NUM_SAMPLERS] = {};
	for (const ShaderInstruction &instruction : code.m_instructions)
	{
		if (instruction.m_op == OP_TEX)
			reads[instruction.m_index] = true;
	}
	if (!material || alphaTest)
		return SHINE_NONE;
	if (receiver == SHADOWS_LIT && cubes & 2 && reads[0] && reads[1])
	{
		if (reads[2] && reads[3])
			return SHINE_PAINT;
		return !reads[2] && g_materials[material - 1].m_reflectance > 0.0f ? SHINE_ROUND : SHINE_NONE;
	}
	return g_materials[material - 1].m_reflectance > 0.0f && GetReliefTexture(code, cubes, alphaTest, receiver) >= 0 ? SHINE_FLAT : SHINE_NONE;
}

// The shine of the sun on a surface (GGX, with the shorter term for shadows between the bumps by Karis), then what it mirrors. rough is the normal, sunlit how much of the sun gets there
static std::string GetMaterialShine(int material, bool mirror)
{
	const MaterialValues &values = g_materials[material - 1];
	std::string text =
		"	vec3 between = normalize(toSun + view);\n"
		"	float a2 = ROUGH * ROUGH * ROUGH * ROUGH, straight = max(dot(rough, between), 0.0), low = max(dot(view, between), 0.0);\n"
		"	float spread = straight * straight * (a2 - 1.0) + 1.0;\n"
		"	float shine = a2 / (spread * spread * max(low * low, 0.1) * (ROUGH * 4.0 + 2.0)) * (BASE + EDGE * pow(1.0 - low, 5.0));\n"
		"	r0.xyz += light.xyz * (min(shine, MOST) * max(dot(rough, toSun), 0.0) * sunlit);\n";
	if (mirror && values.m_mirror > 0.0f)
		text +=
			"	float edge = pow(1.0 - clamp(dot(rough, view), 0.0, 1.0), 5.0);\n"
			"	r0.xyz = mix(r0.xyz, textureLod(surroundings, reflect(-view, rough), ROUGH * BLUR).xyz, (BASE + EDGE * edge) * MIRROR);\n";
	const std::pair<std::string, float> names[] = { { "ROUGH", values.m_roughness }, { "BASE", values.m_reflectance }, { "EDGE", GetEdgeReflectance(values) }, { "MIRROR", values.m_mirror }, { "MOST", MAX_SHINE }, { "BLUR", MIRROR_BLUR } };
	for (const auto &name : names)
	{
		std::string number = std::to_string(name.second);
		for (size_t at = 0; (at = text.find(name.first, at)) != std::string::npos; at += number.size())
			text.replace(at, name.first.size(), number);
	}
	return text;
}

// S is the texture and T its coordinate. The places are seen from the camera, as those in the world are too coarse for differences between two pixels.
// bump: how much more or less of the sun a place gets than the flat surface, dent: the same for the sky
static std::string GetRelief(int texture, bool relief)
{
	std::string text =
		"	float away = 1.0 / gl_FragCoord.w;\n"
		"	vec2 seen = (gl_FragCoord.xy - viewport.xy) * volume.zw * 2.0 - 1.0;\n"
		"	vec3 ray = mat3(camera) * vec3(vec2(seen.x, -seen.y) * volume.xy * away, away);\n"
		"	vec3 right = dFdx(ray), down = dFdy(ray), flat_ = cross(right, down);\n"
		"	flat_ *= (dot(flat_, ray) > 0.0 ? -1.0 : 1.0) / max(length(flat_), 1e-12);\n"
		"	vec3 a = cross(down, flat_), b = cross(flat_, right);\n"
		"	float size = dot(right, a);\n"
		"	size = (size < 0.0 ? -1.0 : 1.0) / max(abs(size), 1e-12);\n"
		"	vec2 du = dFdx(T.xy), dv = dFdy(T.xy), points = vec2(textureSize(S, 0)), next = max(1.0 / points, 0.5 * (abs(du) + abs(dv)));\n"
		// The smaller picture that fits the distance between the points. Without choosing it here, every read would take the slow filter for slanted surfaces
		"	float level = log2(max(next.x * points.x, next.y * points.y));\n"
		// Where in the world the coordinate grows
		"	vec3 toU = (a * du.x + b * dv.x) * size, toV = (a * du.y + b * dv.y) * size;\n"
		"	vec3 view = -normalize(ray);\n"
		"	float slant = dot(view, flat_), share = clamp(2.0 - 2.0 * away / END, 0.0, 1.0);\n"
		"	vec3 along = (view - flat_ * slant) * (SHIFT * share / (slant + 0.4));\n"
		"	T.xy += vec2(dot(toU, along), dot(toV, along)) * (GetHeight(T.xy, level) - 0.5);\n"
		"	float slopeU = GetHeight(T.xy + vec2(next.x, 0.0), level) - GetHeight(T.xy - vec2(next.x, 0.0), level), slopeV = GetHeight(T.xy + vec2(0.0, next.y), level) - GetHeight(T.xy - vec2(0.0, next.y), level);\n"
		"	vec3 rough = normalize(flat_ - (toU * (slopeU / next.x) + toV * (slopeV / next.y)) * (BUMPS * 0.5 * share));\n"
		"	vec3 toSun = -normalize(vec3(toLight[0][0].z, toLight[0][1].z, toLight[0][2].z));\n"
		"	float facing = dot(flat_, toSun), bump = clamp(1.0 + (dot(rough, toSun) - facing) / max(facing, 0.3), 0.0, 2.0), dent = 0.5 + 0.5 * dot(rough, flat_);\n";
	const std::pair<std::string, std::string> names[] =
	{
		{ "S,", "s" + std::to_string(texture) + "," }, { "T.xy", "t" + std::to_string(texture) + ".xy" },
		{ "BUMPS", std::to_string(relief ? RELIEF_BUMPS : 0.0f) }, { "SHIFT", std::to_string(relief ? RELIEF_SHIFT : 0.0f) }, { "END", std::to_string(RELIEF_END) }
	};
	for (const auto &name : names)
	{
		for (size_t at = 0; (at = text.find(name.first, at)) != std::string::npos; at += name.second.size())
			text.replace(at, name.first.size(), name.second);
	}
	return text;
}

std::string WritePixelShader(const ShaderCode &code, unsigned int cubes, bool alphaTest, int receiver, bool relief, int material, bool mirror)
{
	std::string text = "in vec4 d0;\nin vec4 d1;\nin vec4 c0t;\nin vec4 c1t;\nin vec4 c2t;\nin vec4 c3t;\nout vec4 color;\nuniform vec4 pc[8];\nuniform int alphaFunction;\nuniform float alphaReference;\n";
	for (int i = 0; i < NUM_SAMPLERS; i++)
		text += std::string("uniform ") + (cubes & 1 << i ? "samplerCube" : "sampler2D") + " s" + std::to_string(i) + ";\n";
	bool readsMaps = receiver && receiver < SHADOWS_EDGES;
	if (receiver)
		text += s_order;
	if (readsMaps)
		text += s_shadowFunctions;
	if (receiver == SHADOWS_EDGES)
		text += "layout(std140) uniform Occlusion\n{\n	vec4 volume;\n	vec4 area;\n	vec4 look;\n	vec4 scale;\n};\nuniform sampler2D depths;\n";
	SurfaceShine shine = GetShine(code, cubes, alphaTest, receiver, material);
	mirror = mirror && (shine == SHINE_FLAT || shine == SHINE_ROUND);
	if (mirror)
		text += "uniform samplerCube surroundings;\n";
	// Dull paint shows a blurred picture and a wide shine of the sun, polished one the opposite. Half of the angle to what is mirrored is that of the normal
	if (shine == SHINE_PAINT)
		text += "vec4 GetPaint(float polished, vec3 at)\n{\n	vec4 seen = texture(s1, at, (1.0 - polished) * " + std::to_string(PAINT_BLUR) + ");\n"
			"	float rough = mix(0.5, 0.15, polished), a2 = rough * rough * rough * rough;\n"
			"	float straight = 0.5 - 0.5 * dot(normalize(at), normalize(vec3(toLight[0][0].z, toLight[0][1].z, toLight[0][2].z)));\n"
			"	float spread = straight * (a2 - 1.0) + 1.0;\n"
			"	return vec4(seen.xyz, seen.w * 0.7 + min(" + std::to_string(PAINT_COAT) + " * a2 / (spread * spread * (rough * 2.0 + 1.0)), " + std::to_string(MAX_SHINE) + "));\n}\n";
	int surface = relief || shine == SHINE_FLAT ? GetReliefTexture(code, cubes, alphaTest, receiver) : -1;
	if (surface >= 0)
		text += "float GetHeight(vec2 at, float level)\n{\n	return dot(textureLod(s" + std::to_string(surface) + ", at, level).xyz, vec3(0.299, 0.587, 0.114));\n}\n";
	text += "void main()\n{\n	vec4 v0 = d0, v1 = d1, t0 = c0t, t1 = c1t, t2 = c2t, t3 = c3t;\n	vec4 r0 = vec4(0.0), r1 = vec4(0.0), pairA, pairB;\n";
	text += surface >= 0 ? GetRelief(surface, relief) : "	float bump = 1.0, dent = 1.0;\n";
	std::string body = WriteBody(code, cubes);
	if (receiver == SHADOWS_LIT)
	{
		text += "	float painted = clamp((pc[2].y / max(light.y, 0.001) - 0.2) / 0.8, 0.0, 1.0);\n";
		text += GetShadowStart(receiver);
		text += "	vec4 sun = vec4(light.xyz * (0.2 + 0.8 * mix(min(still, moving), painted, far)), pc[2].w);\n";
		for (size_t at; (at = body.find("pc[2]")) != std::string::npos; )
			body.replace(at, 5, "sun");
	}
	if (shine == SHINE_PAINT)
	{
		const std::string plain = "texture(s1, t1.xyz)";
		size_t at = body.find(plain);
		if (at != std::string::npos)
			body.replace(at, plain.size(), "GetPaint(clamp(t0.w, 0.0, 1.0), t1.xyz)");
	}
	text += body;
	// The alpha test compares the 8 bits that the picture gets
	if (alphaTest)
		text += "	float a = floor(clamp(r0.w, 0.0, 1.0) * 255.0 + 0.5);\n"
			"	if (alphaFunction != 8 && !(alphaFunction == 5 ? a > alphaReference : alphaFunction == 7 ? a >= alphaReference : alphaFunction == 2 ? a < alphaReference\n"
			"		: alphaFunction == 4 ? a <= alphaReference : alphaFunction == 3 ? a == alphaReference : alphaFunction == 6 ? a != alphaReference : false))\n		discard;\n";
	// Pictures that face the sun are equally deep everywhere, so each one gets a pattern of its own and several behind each other let less through than one
	if (receiver == SHADOWS_SOFT)
		text += "	if (r0.w <= fract(GetOrder() + fract(gl_FragCoord.z * 7919.0)))\n		discard;\n";
	else if (receiver == SHADOWS_EDGES)
		text += "	r0.w *= clamp((volume.w / (texture(depths, gl_FragCoord.xy * scale.zw).x - volume.z) - 1.0 / gl_FragCoord.w) * scale.y, 0.0, 1.0);\n";
	else if (readsMaps && receiver != SHADOWS_LIT)
		text += std::string("	float painted = ") + (receiver == SHADOWS_GROUND ? "t0.w" : "1.0") + ";\n" + GetShadowStart(receiver);
	if (receiver == SHADOWS_GROUND)
		text += "	vec3 strength = texture(sunMap, c0t.xy).xyz;\n	r0.xyz *= (GetSky(place) * dent + strength * bump * mix(min(still, moving), t0.w, far)) / (1.0 + strength * t0.w);\n";
	else if (receiver == SHADOWS_PAINTED)
		text += "	still *= 1.0 - far;\n	r0.xyz *= (GetSky(place) * dent + sunlight.xyz * bump * min(still, moving)) / (1.0 + sunlight.xyz * still);\n";
	if (shine == SHINE_ROUND)
		text += "	vec3 rough = normalize(c1t.xyz), view = normalize(camera[3].xyz - place), toSun = -normalize(vec3(toLight[0][0].z, toLight[0][1].z, toLight[0][2].z));\n";
	if (shine == SHINE_FLAT || shine == SHINE_ROUND)
		text += "	float sunlit = mix(min(still, moving), painted, far);\n" + GetMaterialShine(material, mirror);
	// A picture of 8 bits a colour does the same by itself, one of 16 does not (glow.h)
	return text + "	color = vec4(clamp(r0.xyz, 0.0, 16.0), clamp(r0.w, 0.0, 1.0));\n}\n";
}
