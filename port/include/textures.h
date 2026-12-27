// Textures of the player in place of those of the game, port/src/Textures.cpp and port/game/Textures.cpp.
#ifndef PORT_TEXTURES_H
#define PORT_TEXTURES_H

#include <vector>

struct TextureFile
{
	enum Format { BGRX, BGRA, DXT1, DXT3, DXT5 };
	// Bytes of a level, and of a row of pixels or blocks in it
	unsigned int GetPitch(unsigned int level) const;
	unsigned int GetSize(unsigned int level) const;
	unsigned int GetWidth(unsigned int level) const { return m_width >> level ? m_width >> level : 1; }
	unsigned int GetHeight(unsigned int level) const { return m_height >> level ? m_height >> level : 1; }

	unsigned int m_width, m_height, m_numLevels;
	Format m_format;
	const unsigned char *m_data;	// all levels, the largest one first. Belongs to the port, as the game has its own new and delete, and is there until the next one is read
};
// name: that of the game. False: there is none in the folder "Textures" of the player, or it cannot be used, which is written to the console
bool ReadPlayersTexture(const char *name, TextureFile &file);
// Finer than a texture can say with its colours: from the files NAME_normal.dds and NAME_roughness.dds beside NAME.dds in that folder, for all that draws the surface
struct TextureMaps
{
	int m_kinds;					// MATERIAL_HAS_NORMALS, MATERIAL_HAS_ROUGHNESS (materials.h)
	unsigned int m_width, m_height, m_numLevels;
	// All levels, the largest first, as D3DFMT_A8R8G8B8: red and green are the normal to the right and up in the picture (128 is 0), blue the roughness (0 a mirror, 255 matt). What has no file is flat and matt
	std::vector<unsigned char> m_pixels;
};
bool ReadPlayersMaps(const char *name, TextureMaps &maps);
// file then points into data
bool ParseTexture(std::vector<unsigned char> &data, TextureFile &file, const char *&problem);

class Texture;
struct IDirect3DTexture9;
// Gives a texture of the game its maps when there are some
void PortLoadMaps(IDirect3DTexture9 *texture, const char *name);
// texture: NULL for a new one. NULL: the game loads its own. It keeps the width and height of its own, by which the menu lays out its pictures
Texture *PortLoadTexture(Texture *texture, const char *name, int flags);

#endif
