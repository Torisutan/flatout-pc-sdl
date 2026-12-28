#include "materials.h"
#include <ctype.h>
#include <string>

const MaterialValues g_materials[NUM_MATERIALS] =
{
	{ 1.0f, 0.0f, 0.0f }, { 0.75f, 0.03f, 0.0f }, { 0.2f, 0.04f, 0.9f }, { 0.25f, 0.05f, 0.8f }, { 0.5f, 0.03f, 0.0f }, { 0.4f, 0.3f, 0.5f }, { 0.35f, 0.04f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }
};

SurfaceMaterial FindMaterial(const char *textureName)
{
	// The first part that is in the name counts
	static const struct { const char *m_part; SurfaceMaterial m_material; } parts[] =
	{
		{ "_background", MATERIAL_ROUGH }, { "alpha_", MATERIAL_ROUGH }, { "rust", MATERIAL_ROUGH }, { "metal_bridge_concrete", MATERIAL_ROUGH }, { "metal_bridge_wood", MATERIAL_ROUGH },
		{ "_wet", MATERIAL_WET }, { "concrete_water", MATERIAL_WET },
		{ "road_ice", MATERIAL_ICE }, { "road_snowice", MATERIAL_ICE },
		{ "snowmobile", MATERIAL_PLASTIC }, { "snowrailing", MATERIAL_ROUGH }, { "snow", MATERIAL_SNOW },
		{ "tarmac", MATERIAL_TARMAC }, { "road_hard", MATERIAL_TARMAC }, { "road_bowlingalley", MATERIAL_WET },
		{ "metal", MATERIAL_METAL }, { "steel", MATERIAL_METAL }, { "gasbottle", MATERIAL_METAL }, { "barrels", MATERIAL_METAL }, { "lightpole", MATERIAL_METAL }, { "railing", MATERIAL_METAL },
		{ "roadsigns", MATERIAL_PLASTIC }, { "ground_sign", MATERIAL_PLASTIC }, { "sponsorsigns", MATERIAL_PLASTIC }, { "big_ad", MATERIAL_PLASTIC }, { "cone", MATERIAL_PLASTIC }, { "bowling_pin", MATERIAL_PLASTIC },
		{ "sandwall", MATERIAL_ROUGH }, { "mud_concrete", MATERIAL_ROUGH }, { "road_medium", MATERIAL_MUD }, { "road_mediunsoft", MATERIAL_MUD }, { "road_softmedium", MATERIAL_MUD }, { "road_soft", MATERIAL_LOOSE },
		{ "road_mud", MATERIAL_MUD }, { "erosion", MATERIAL_LOOSE }, { "sand", MATERIAL_LOOSE }, { "side_mould", MATERIAL_LOOSE }, { "roadbase", MATERIAL_LOOSE }
	};
	std::string name(textureName);
	size_t folder = name.find_last_of("/\\");
	if (folder != std::string::npos)
		name.erase(0, folder + 1);
	for (char &c : name)
		c = (char)tolower((unsigned char)c);
	for (const auto &part : parts)
	{
		if (name.find(part.m_part) != std::string::npos)
			return part.m_material;
	}
	return MATERIAL_ROUGH;
}
