#ifndef PORT_INCLUDE_MATERIALS_H
#define PORT_INCLUDE_MATERIALS_H

// What the surfaces are made of (OPTION_MATERIALS), told by the names of their textures. The shaders calculate the shine of the sun and what is mirrored from it
enum SurfaceMaterial
{
	MATERIAL_ROUGH,			// everything without a shine that one would see
	MATERIAL_TARMAC,
	MATERIAL_WET,
	MATERIAL_ICE,
	MATERIAL_SNOW,
	MATERIAL_METAL,
	MATERIAL_PLASTIC,		// painted signs, cones, tiles
	MATERIAL_LOOSE,			// gravel, mud and sand: as rough, but with lumps (OPTION_RELIEF 2)
	MATERIAL_MUD,			// the same, and wet enough for water in the ruts (OPTION_RELIEF 3)
	NUM_MATERIALS,
	// Added to it when the player has maps for the texture (textures.h)
	MATERIAL_HAS_NORMALS = 16,
	MATERIAL_HAS_ROUGHNESS = 32,
	// And a SurfaceRelief, this many times
	MATERIAL_RELIEF = 64
};
// How deep a surface is between the lowest and the highest place of its texture (OPTION_RELIEF 2), told by the name as well
enum SurfaceRelief
{
	RELIEF_FLAT,			// signs, leaves, water, smooth pipes, and all that is not part of a track
	RELIEF_FINE,
	RELIEF_LOW,
	RELIEF_MIDDLE,
	RELIEF_HIGH,
	RELIEF_JOINTS,			// bright mortar: here the dark places are the high ones
	RELIEF_TREAD,			// tyres with their rims, nearly black: small differences count more
	NUM_RELIEFS
};
struct MaterialValues
{
	float m_roughness;		// 0 a mirror, 1 matt
	float m_reflectance;	// how much of the light is mirrored when one looks straight at it
	float m_mirror;			// how much of the surroundings can be seen in it, 0 for none
};
// How much more is mirrored when one looks along the surface. Bumps are in the way of that
inline float GetEdgeReflectance(const MaterialValues &values)
{
	float most = 1.0f - values.m_roughness - values.m_reflectance;
	return most > 0.0f ? most : 0.0f;
}
extern const MaterialValues g_materials[NUM_MATERIALS];
SurfaceMaterial FindMaterial(const char *textureName);
extern const float g_reliefs[NUM_RELIEFS];		// meters, less than 0 when dark is high. Also in path.glsl
SurfaceRelief FindRelief(const char *textureName);

#endif
