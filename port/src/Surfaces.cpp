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

static const std::string s_plain = "	t0.xyzw = (texture(s0, t0.xy)).xyzw;\n	r0.xyzw = (t0 * v0).xyzw;\n";		// no light in it
#define PAIR(a, b) "	pairA = " a ";\n	pairB = " b ";\n"
static const std::string s_thingStart = "	t0.xyzw = (texture(s0, t0.xy)).xyzw;\n	t1.xyzw = (texture(s1, t1.xyz)).xyzw;\n", s_thingEnd = "	r0.xyz = pairA.xyz;\n	r0.w = pairB.w;\n";
static const std::string s_thing = s_thingStart + PAIR("clamp(t1.wwww * pc[2] + v0, 0.0, 1.0)", "t0.wwww") + s_thingEnd + "	r0.xyz = (r0 * t0).xyz;\n";
static const std::string s_doubledThing = s_thingStart + PAIR("(t1.wwww * pc[2] + v0) * 0.5", "t0.wwww") + s_thingEnd + "	r0.xyz = (clamp((r0 * t0) * 2.0, 0.0, 1.0)).xyz;\n";
static const std::string s_paint = s_thingStart + "	t2.xyzw = (texture(s2, t2.xy)).xyzw;\n	t3.xyzw = (texture(s3, t3.xyz)).xyzw;\n	r0.xyzw = (v1.wwww * (t2 - t0) + t0).xyzw;\n"
	PAIR("(t3.wwww * pc[2] + v0) * 0.5", "r0.wwww * t1.wwww") "	r1.xyz = pairA.xyz;\n	t1.w = pairB.w;\n"
	PAIR("(pc[2] * t1.wwww) * 0.5", "clamp(r0.wwww * v0.wwww, 0.0, 1.0)") "	t2.xyz = pairA.xyz;\n	r1.w = pairB.w;\n"
	"	r0.xyz = (clamp((r0 * r1 + t2) * 2.0, 0.0, 1.0)).xyz;\n	r0.xyz = (r1.wwww * (t1 - r0) + r0).xyz;\n";

static const std::string s_clouds = "	t0.xyzw = (texture(s0, t0.xy)).xyzw;\n	pairA = clamp((t0 * v0) * 2.0, 0.0, 1.0);\n	pairB = clamp((t0 * v0) * 2.0, 0.0, 1.0);\n	r0.xyz = pairA.xyz;\n	r0.w = pairB.w;\n";
static const std::string s_glass =
	"	t0.xyzw = (texture(s0, t0.xy)).xyzw;\n	t1.xyzw = (texture(s1, t1.xyz)).xyzw;\n	t2.xyzw = (texture(s2, t2.xyz)).xyzw;\n"
	PAIR("clamp(t2.wwww * pc[2] + v0, 0.0, 1.0)", "clamp(v0 + t0, 0.0, 1.0)") "	t2.xyz = pairA.xyz;\n	r0.w = pairB.w;\n"
	PAIR("t0 * t2", "clamp(v0 - t0, 0.0, 1.0)") "	t0.xyz = pairA.xyz;\n	r1.w = pairB.w;\n"
	PAIR("r1.wwww * (t1 - t0) + t0", "r1 * t1") "	r0.xyz = pairA.xyz;\n	r1.w = pairB.w;\n"
	PAIR("clamp(pc[2] * r1.wwww + r0, 0.0, 1.0)", "clamp(t1 * pc[7] + r0, 0.0, 1.0)") "	r0.xyz = pairA.xyz;\n	r0.w = pairB.w;\n";
static const std::string s_water =
	"	t0.xyzw = (texture(s0, t0.xy)).xyzw;\n"
	"	t1.xyzw = (texture(s1, t1.xy)).xyzw;\n"
	"	t2.xyzw = (texture(s2, t2.xyz)).xyzw;\n"
	"	t3.xyzw = (texture(s3, t3.xyz)).xyzw;\n"
	"	r1.xyzw = (clamp((t0 + t1) * 0.5, 0.0, 1.0)).xyzw;\n"
	"	r0.xyzw = (clamp(vec4(dot((r1 * 2.0 - 1.0).xyz, (r1 * 2.0 - 1.0).xyz)), 0.0, 1.0)).xyzw;\n"
	"	r1.xyzw = ((r1 - 0.5) * (1.0 - r0) + (r1 * 2.0 - 1.0)).xyzw;\n"
	"	r0.xyzw = (clamp(vec4(dot((v0 * 2.0 - 1.0).xyz, (v0 * 2.0 - 1.0).xyz)), 0.0, 1.0)).xyzw;\n"
	"	r0.xyzw = ((v0 - 0.5) * (1.0 - r0) + (v0 * 2.0 - 1.0)).xyzw;\n"
	"	r1.xyzw = (clamp(vec4(dot(r1.xyz, r0.xyz)), 0.0, 1.0)).xyzw;\n"
	"	r0.xyzw = (r1 * (t3 - t2) + t2).xyzw;\n";
static const struct { const char *m_name; bool m_isWhole; } s_settings[] =
{
	{ "GLARE", true }, { "HAS_BUMPS", true }, { "SHINES", true }, { "BUMPS", false }, { "SHIFT", false }, { "ROUGHNESS", false }, { "REFLECTANCE", false }, { "EDGE", false }, { "MIRROR", false },
	{ "DOUBLED", true }, { "LINEAR", true }, { "MAPS", true }, { "GRAIN", false }, { "DEEP", false }, { "RAIN", false }, { "RUTS", false }, { "WET_RUTS", true }, { "DIRT", true }, { "ICE", true }, { "alphaFunction", true }, { "alphaReference", false }
};
static const float RELIEF_BUMPS = 0.02f, RELIEF_SHIFT = 0.03f, PAINT_BUMPS = 0.012f;		// meters
static const float s_deep[1 + NUM_MATERIALS] = { 0.0f, 0.0f, 0.02f, 0.0f, 0.0f, 0.04f, 0.0f, 0.0f, 0.08f, 0.08f };		// meters, by material. The first is without OPTION_MATERIALS
static const float s_film[1 + NUM_MATERIALS] = { 0.4f, 0.4f, 0.8f, 1.0f, 0.0f, 0.0f, 0.8f, 0.8f, 0.35f, 0.35f };		// of water in the rain, the same
static const float s_ruts[1 + NUM_MATERIALS] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.09f, 0.0f, 0.0f, 0.13f, 0.15f };		// meters, the same
static const int NUM_SETTINGS = sizeof(s_settings) / sizeof(s_settings[0]);
static_assert(sizeof(SurfaceSettings) == NUM_SETTINGS * 4, "a setting without a name");
static const int NUM_FIXED_SETTINGS = NUM_SETTINGS - 2;		// without the alpha test
static const char *const s_kinds[NUM_SURFACES] = { "GROUND", "PAINTED", "THING", "PAINT", "WATER", "CLOUDS", "GLASS" };

bool g_linearLight, g_deepGround, g_hasRuts, g_wetGround, g_dirtyCars;

bool FindSurface(const ShaderCode &code, unsigned int cubes, bool alphaTest, int receiver, bool relief, int material, bool mirror, Surface &surface)
{
	if (receiver == SHADOWS_NONE || receiver >= SHADOWS_EDGES)
		return false;
	surface = Surface();
	std::string body = WriteShaderBody(code, cubes);
	if (receiver == SHADOWS_CLOUDS)
	{
		surface.m_kind = SURFACE_CLOUDS;
		surface.m_settings.m_linear = g_linearLight;
		return body == s_clouds;		// its alpha test only leaves out what cannot be seen
	}
	if (receiver == SHADOWS_WATER)
	{
		surface.m_kind = SURFACE_WATER;
		surface.m_mirrors = true;
		surface.m_settings.m_linear = g_linearLight;
		return mirror && body == s_water;
	}
	if (receiver == SHADOWS_GLASS)
	{
		surface.m_kind = SURFACE_GLASS;
		return body == s_glass;		// not the broken ones. Never so clear that the alpha test would leave something out
	}
	bool isKnown;
	if (receiver == SHADOWS_LIT)
	{
		if (body == s_plain)
			return false;
		surface.m_kind = body == s_paint ? SURFACE_PAINT : SURFACE_THING;
		surface.m_settings.m_doubled = body == s_doubledThing;
		surface.m_hasHoles = alphaTest;
		isKnown = surface.m_kind == SURFACE_PAINT ? !alphaTest : surface.m_settings.m_doubled || body == s_thing;
	}
	else
	{
		surface.m_kind = receiver == SHADOWS_GROUND ? SURFACE_GROUND : SURFACE_PAINTED;
		surface.m_settings.m_glare = receiver == SHADOWS_GROUND && body == std::string(s_ground) + s_glare;
		isKnown = !alphaTest && (surface.m_settings.m_glare || body == (receiver == SHADOWS_GROUND ? s_ground : s_painted));
	}
	if (!isKnown)
	{
		fprintf(stderr, "surfaces: not known, stays as in the original:\n%s", body.c_str());
		return false;
	}
	SurfaceSettings &settings = surface.m_settings;
	settings.m_linear = g_linearLight;
	settings.m_dirt = g_dirtyCars && receiver == SHADOWS_LIT;
	settings.m_maps = alphaTest ? 0 : material / MATERIAL_HAS_NORMALS;
	material %= MATERIAL_HAS_NORMALS;
	const bool hasNormals = settings.m_maps & 1, hasRoughness = settings.m_maps & 2;
	if (surface.m_kind == SURFACE_PAINT)
	{
		settings.m_shines = material != 0;
		settings.m_hasBumps = material && relief;
		settings.m_bumps = PAINT_BUMPS;
		settings.m_rain = g_wetGround && material ? 1.0f : 0.0f;
		surface.m_mirrors = mirror && g_linearLight;
		return true;
	}
	if (relief && surface.m_kind != SURFACE_THING)
	{
		settings.m_bumps = RELIEF_BUMPS;
		settings.m_shift = RELIEF_SHIFT;
		settings.m_grain = surface.m_kind == SURFACE_GROUND;		// a pattern on a wall would come back in small
		if (g_deepGround && surface.m_kind == SURFACE_GROUND)
			settings.m_deep = s_deep[material];
	}
	if (material && !alphaTest && (hasRoughness || g_materials[material - 1].m_reflectance > 0.0f))
	{
		static const MaterialValues unknown = { 1.0f, 0.04f, 0.5f };		// as most things, with the roughness of the player
		const MaterialValues &values = g_materials[material - 1].m_reflectance > 0.0f ? g_materials[material - 1] : unknown;
		settings.m_shines = 1;
		settings.m_roughness = values.m_roughness;
		settings.m_reflectance = values.m_reflectance;
		settings.m_edge = GetEdgeReflectance(values);
		settings.m_mirror = values.m_mirror;
		settings.m_ice = surface.m_kind == SURFACE_GROUND && material == 1 + MATERIAL_ICE;
		surface.m_mirrors = mirror && values.m_mirror > 0.0f;
	}
	if (surface.m_kind == SURFACE_THING && !alphaTest)		// the light of the sky
		surface.m_mirrors |= mirror && g_linearLight;
	if (g_wetGround && surface.m_kind == SURFACE_GROUND && s_film[material] > 0.0f)
	{
		settings.m_rain = s_film[material];
		surface.m_mirrors = mirror;
	}
	if (g_hasRuts && mirror && surface.m_kind == SURFACE_GROUND && s_ruts[material] > 0.0f)		// the place of their map is behind those for what is mirrored
	{
		settings.m_ruts = s_ruts[material];
		settings.m_wetRuts = material == 1 + MATERIAL_MUD;
		surface.m_mirrors = true;
	}
	settings.m_hasBumps = relief || settings.m_shines || hasNormals || settings.m_rain > 0.0f;
	return true;
}

std::string WriteSurfaceShader(const Surface &surface)
{
	std::string text = std::string("#define ") + s_kinds[surface.m_kind] + "\n" + (surface.m_mirrors ? "#define MIRRORS\n" : "") + (surface.m_hasHoles ? "#define HOLES\n" : "");
	const char *settings = (const char *)&surface.m_settings;
	for (int i = 0; i < NUM_FIXED_SETTINGS; i++)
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
	static const struct { const unsigned int *m_words; size_t m_size; } codes[NUM_SURFACES][3] =
	{
		{ { s_groundCode, sizeof(s_groundCode) }, { s_groundMirrorCode, sizeof(s_groundMirrorCode) } },
		{ { s_paintedCode, sizeof(s_paintedCode) }, { s_paintedMirrorCode, sizeof(s_paintedMirrorCode) } },
		{ { s_thingCode, sizeof(s_thingCode) }, { s_thingMirrorCode, sizeof(s_thingMirrorCode) }, { s_thingHolesCode, sizeof(s_thingHolesCode) } },
		{ { s_paintCode, sizeof(s_paintCode) }, { s_paintMirrorCode, sizeof(s_paintMirrorCode) } },
		{ {}, { s_waterCode, sizeof(s_waterCode) } },
		{ { s_cloudsCode, sizeof(s_cloudsCode) } },
		{ { s_glassCode, sizeof(s_glassCode) } }
	};
	const auto &code = codes[surface.m_kind][surface.m_hasHoles ? 2 : surface.m_mirrors];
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
