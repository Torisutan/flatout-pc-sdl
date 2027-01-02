#include "materials.h"
#include <ctype.h>
#include <string>

const MaterialValues g_materials[NUM_MATERIALS] =
{
	{ 1.0f, 0.0f, 0.0f }, { 0.75f, 0.03f, 0.0f }, { 0.2f, 0.04f, 0.9f }, { 0.25f, 0.05f, 0.8f }, { 0.5f, 0.03f, 0.0f }, { 0.4f, 0.3f, 0.5f }, { 0.35f, 0.04f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }
};

// Without the folder, in small letters
static std::string GetPlainName(const char *textureName)
{
	std::string name(textureName);
	size_t folder = name.find_last_of("/\\");
	if (folder != std::string::npos)
		name.erase(0, folder + 1);
	for (char &c : name)
		c = (char)tolower((unsigned char)c);
	return name;
}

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
	const std::string name = GetPlainName(textureName);
	for (const auto &part : parts)
	{
		if (name.find(part.m_part) != std::string::npos)
			return part.m_material;
	}
	return MATERIAL_ROUGH;
}

const float g_reliefs[NUM_RELIEFS] = { 0.0f, 0.01f, 0.02f, 0.04f, 0.08f, -0.02f, 0.015f };

SurfaceRelief FindRelief(const char *textureName)
{
	// The first part that is in the name counts. What is not here is part of a building or a thing and gets a little
	static const struct { const char *m_part; SurfaceRelief m_relief; } parts[] =
	{
		// Flat: pictures on something, what is smooth, and what is no surface
		{ "alpha", RELIEF_FLAT }, { "background", RELIEF_FLAT }, { "map_", RELIEF_FLAT }, { "lightmap", RELIEF_FLAT }, { "particles", RELIEF_FLAT }, { "plants", RELIEF_FLAT }, { "skidmark", RELIEF_FLAT },
		{ "water.", RELIEF_FLAT }, { "signs", RELIEF_FLAT }, { "sign_", RELIEF_FLAT }, { "signpost", RELIEF_FLAT }, { "adverts", RELIEF_FLAT }, { "_ad", RELIEF_FLAT }, { "ad_arc", RELIEF_FLAT }, { "warn", RELIEF_FLAT },
		{ "darts", RELIEF_FLAT }, { "circus_frame_addition", RELIEF_FLAT }, { "circus_frame_clown", RELIEF_FLAT }, { "circus_frame_ornaments", RELIEF_FLAT }, { "stadion_audience", RELIEF_FLAT },
		{ "indoor_wall", RELIEF_FLAT }, { "wallpaper", RELIEF_FLAT }, { "pipe", RELIEF_FLAT }, { "lightpole", RELIEF_FLAT }, { "flagpost", RELIEF_FLAT }, { "flap_", RELIEF_FLAT }, { "smallpost", RELIEF_FLAT },
		{ "bowling", RELIEF_FLAT }, { "cone", RELIEF_FLAT }, { "bucket", RELIEF_FLAT }, { "extinguisher", RELIEF_FLAT }, { "gasbottle", RELIEF_FLAT }, { "vending", RELIEF_FLAT }, { "postbox", RELIEF_FLAT },
		{ "spot_light", RELIEF_FLAT }, { "street_lamp", RELIEF_FLAT }, { "traffic_light", RELIEF_FLAT }, { "parking_meter", RELIEF_FLAT }, { "tripod", RELIEF_FLAT }, { "winterstart", RELIEF_FLAT }, { "lifering", RELIEF_FLAT },
		{ "market_fish.", RELIEF_FLAT }, { "market_fruits", RELIEF_FLAT }, { "sunscreen", RELIEF_FLAT }, { "marquee", RELIEF_FLAT }, { "tent", RELIEF_FLAT }, { "mattress", RELIEF_FLAT }, { "garden_gate", RELIEF_FLAT },
		{ "tires", RELIEF_TREAD }, { "sporttartan", RELIEF_FLAT }, { "truck_dump_sand", RELIEF_MIDDLE },
		// Vehicles are painted sheet metal
		{ "car_", RELIEF_FLAT }, { "truck", RELIEF_FLAT }, { "tractor", RELIEF_FLAT }, { "trailer", RELIEF_FLAT }, { "motorhome", RELIEF_FLAT }, { "snowmobile", RELIEF_FLAT }, { "excavator", RELIEF_FLAT },
		{ "grader", RELIEF_FLAT }, { "harvester", RELIEF_FLAT }, { "lorry", RELIEF_FLAT }, { "fishing_boat_modern", RELIEF_FLAT },
		// Stones with mortar
		{ "town_old_brick_wall", RELIEF_JOINTS }, { "townbuilding_bricks", RELIEF_JOINTS },
		{ "rockwall", RELIEF_MIDDLE }, { "stonewall", RELIEF_MIDDLE }, { "brick", RELIEF_LOW },
		// Roofs, sheets with waves, bark, straw and stones
		{ "barn_old_roof_winter", RELIEF_JOINTS }, { "barn_old_roof", RELIEF_MIDDLE }, { "small_barn_roof", RELIEF_MIDDLE }, { "cabin_roof", RELIEF_LOW }, { "house_obj_c_roof", RELIEF_MIDDLE }, { "house_c_roof", RELIEF_MIDDLE },
		{ "townbuildings_roof", RELIEF_LOW }, { "ceiling_browntile", RELIEF_MIDDLE }, { "metalroof", RELIEF_MIDDLE }, { "autorepair_", RELIEF_LOW }, { "shelter_roof", RELIEF_LOW }, { "metalwall", RELIEF_LOW },
		{ "treetrunk", RELIEF_MIDDLE }, { "fallentree", RELIEF_MIDDLE }, { "log_trunk", RELIEF_MIDDLE }, { "logs", RELIEF_LOW }, { "hay_bale", RELIEF_MIDDLE }, { "rope", RELIEF_LOW },
		{ "stone_", RELIEF_HIGH }, { "nascar_stand_stairs", RELIEF_LOW },
		// Boards and slabs with gaps
		{ "boards", RELIEF_LOW }, { "boarding", RELIEF_LOW }, { "barn_", RELIEF_LOW }, { "gas_station_walls", RELIEF_LOW }, { "house_d_wall", RELIEF_LOW }, { "house_a", RELIEF_LOW }, { "farmhousewall", RELIEF_LOW },
		{ "outerwall", RELIEF_LOW }, { "warehouse_wall", RELIEF_LOW }, { "workshop_b_wall", RELIEF_LOW }, { "barracks_wall", RELIEF_LOW }, { "hut_wall", RELIEF_LOW }, { "tower_big_wall", RELIEF_LOW },
		{ "wall_wood", RELIEF_LOW }, { "audience_derby", RELIEF_LOW }, { "garage_concrete_b", RELIEF_LOW }, { "bridge_wood", RELIEF_LOW }, { "winterpier_roof", RELIEF_LOW }, { "woodenbox", RELIEF_LOW },
		{ "indoor_roof_floor", RELIEF_LOW }, { "outdoor_roof", RELIEF_LOW }, { "_uppersurface", RELIEF_LOW }, { "town_red_wall", RELIEF_LOW }, { "stadion_concrete.", RELIEF_LOW }, { "derby_concrete", RELIEF_LOW },
		{ "tarmac_piece", RELIEF_LOW },
		// Ground that is neither loose nor a road (the others: below)
		{ "bank_rock", RELIEF_HIGH }, { "ditch", RELIEF_HIGH }, { "forest", RELIEF_MIDDLE }, { "logging", RELIEF_MIDDLE }, { "field", RELIEF_MIDDLE }, { "grass", RELIEF_LOW }, { "side_town", RELIEF_LOW }
	};
	std::string path(textureName);
	for (char &c : path)
		c = c == '\\' ? '/' : (char)tolower((unsigned char)c);
	if (path.find("cars/shared/tire_") != std::string::npos)
		return RELIEF_TREAD;
	if (path.find("tracks/") == std::string::npos || path.find("tracks/menu/") != std::string::npos)
		return RELIEF_FLAT;
	const std::string name = GetPlainName(textureName);
	if (name.compare(0, 4, "sdm_") == 0 || name.compare(0, 3, "dm_") == 0)
	{
		switch (FindMaterial(textureName))
		{
		case MATERIAL_TARMAC: return RELIEF_LOW;
		case MATERIAL_SNOW: return RELIEF_MIDDLE;
		case MATERIAL_LOOSE: case MATERIAL_MUD: return RELIEF_HIGH;
		case MATERIAL_ICE: case MATERIAL_WET: return RELIEF_FLAT;
		default: break;
		}
	}
	for (const auto &part : parts)
	{
		if (name.find(part.m_part) != std::string::npos)
			return part.m_relief;
	}
	return RELIEF_FINE;
}
