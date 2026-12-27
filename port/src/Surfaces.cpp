#include "Surfaces.h"
#include <stdio.h>
#include <string.h>
#include "GlShader.h"
#include "SurfaceShaders.h"
#include "materials.h"
#include "shadows.h"

// What the shaders of the game for a kind of surface do, as WriteShaderBody says it
static const char *const s_ground = "	t0.xyzw = (texture(s0, t0.xy)).xyzw;\n	t1.xyzw = (texture(s1, t1.xy)).xyzw;\n	r0.xyzw = (t0 * t1).xyzw;\n";
static const char *const s_glare = "	r0.xyz = (clamp(v0 * r0.wwww + r0, 0.0, 1.0)).xyz;\n";

static const char *const s_painted = "	t0.xyzw = (texture(s0, t0.xy)).xyzw;\n	pairA = clamp((t0 * v0) * 2.0, 0.0, 1.0);\n	pairB = t0 * v0;\n	r0.xyz = pairA.xyz;\n	r0.w = pairB.w;\n";

static const struct { const char *m_name; bool m_isWhole; } s_settings[] =
{
	{ "GLARE", true }, { "HAS_BUMPS", true }, { "SHINES", true }, { "BUMPS", false }, { "SHIFT", false }, { "ROUGHNESS", false }, { "REFLECTANCE", false }, { "EDGE", false }, { "MIRROR", false }
};
static const float RELIEF_BUMPS = 0.02f, RELIEF_SHIFT = 0.03f;		// meters
static const int NUM_SETTINGS = sizeof(s_settings) / sizeof(s_settings[0]);
static_assert(sizeof(SurfaceSettings) == NUM_SETTINGS * 4, "a setting without a name");
static const char *const s_kinds[NUM_SURFACES] = { "GROUND", "PAINTED" };

bool FindSurface(const ShaderCode &code, unsigned int cubes, bool alphaTest, int receiver, bool relief, int material, bool mirror, Surface &surface)
{
	if (receiver != SHADOWS_GROUND && receiver != SHADOWS_PAINTED)
		return false;
	surface = Surface();
	surface.m_kind = receiver == SHADOWS_GROUND ? SURFACE_GROUND : SURFACE_PAINTED;
	std::string body = WriteShaderBody(code, cubes);
	surface.m_settings.m_glare = receiver == SHADOWS_GROUND && body == std::string(s_ground) + s_glare;
	if (alphaTest || (!surface.m_settings.m_glare && body != (receiver == SHADOWS_GROUND ? s_ground : s_painted)))
	{
		fprintf(stderr, "surfaces: not known, stays as in the original:\n%s", body.c_str());
		return false;
	}
	SurfaceSettings &settings = surface.m_settings;
	if (relief)
	{
		settings.m_bumps = RELIEF_BUMPS;
		settings.m_shift = RELIEF_SHIFT;
	}
	if (material && g_materials[material - 1].m_reflectance > 0.0f)
	{
		const MaterialValues &values = g_materials[material - 1];
		settings.m_shines = 1;
		settings.m_roughness = values.m_roughness;
		settings.m_reflectance = values.m_reflectance;
		settings.m_edge = GetEdgeReflectance(values);
		settings.m_mirror = values.m_mirror;
		surface.m_mirrors = mirror && values.m_mirror > 0.0f;
	}
	settings.m_hasBumps = relief || settings.m_shines;
	return true;
}

std::string WriteSurfaceShader(const Surface &surface)
{
	std::string text = std::string("#define ") + s_kinds[surface.m_kind] + "\n" + (surface.m_mirrors ? "#define MIRRORS\n" : "");
	const char *settings = (const char *)&surface.m_settings;
	for (int i = 0; i < NUM_SETTINGS; i++)
	{
		int whole;
		float number;
		memcpy(&whole, settings + i * 4, 4);
		memcpy(&number, settings + i * 4, 4);
		text += std::string(s_settings[i].m_isWhole ? "const int " : "const float ") + s_settings[i].m_name + " = " + (s_settings[i].m_isWhole ? std::to_string(whole) : std::to_string(number)) + ";\n";
	}
	return text + s_surfacesText;
}

// The interface of SDL cannot give settings to a shader (specialization constants), but their values stand in the words: OpDecorate says which number a constant has
std::vector<unsigned int> MakeSpirvSurface(const Surface &surface)
{
	static const struct { const unsigned int *m_words; size_t m_size; } codes[NUM_SURFACES][2] =
	{
		{ { s_groundCode, sizeof(s_groundCode) }, { s_groundMirrorCode, sizeof(s_groundMirrorCode) } },
		{ { s_paintedCode, sizeof(s_paintedCode) }, { s_paintedMirrorCode, sizeof(s_paintedMirrorCode) } }
	};
	const auto &code = codes[surface.m_kind][surface.m_mirrors];
	std::vector<unsigned int> words(code.m_words, code.m_words + code.m_size / 4), numbers(words[3], ~0u);		// the setting for each result
	enum { HEADER = 5, OpSpecConstant = 50, OpDecorate = 71, SpecId = 1 };
	for (size_t i = HEADER; i < words.size() && words[i] >> 16; i += words[i] >> 16)
	{
		unsigned int op = words[i] & 0xFFFF;
		if (op == OpDecorate && words[i + 2] == SpecId)
			numbers[words[i + 1]] = words[i + 3];
		else if (op == OpSpecConstant && numbers[words[i + 2]] < (unsigned int)NUM_SETTINGS)
			memcpy(&words[i + 3], (const char *)&surface.m_settings + numbers[words[i + 2]] * 4, 4);
	}
	return words;
}
