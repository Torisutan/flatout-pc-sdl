// Puts the textures of the player in place of those of the game.
#include <stdlib.h>
#include "DeviceTexture.h"
#include "File.h"
#include "Image.h"
#include "RenderDevice.h"
#include "materials.h"
#include "options.h"
#include "textures.h"

namespace
{
// The size that the game would give its own one
void GetOwnSize(const char *name, int flags, unsigned int &width, unsigned int &height)
{
	std::string dds(name);
	dds.replace(dds.size() - 3, 3, "dds");
	unsigned int numLevels = 2;
	if (FileExists(dds.c_str(), 0))
	{
		File file;
		file.Open(dds.c_str(), STREAM_READ | FILE_UNK8);
		unsigned char head[32];
		file.Read(head, sizeof(head));
		height = head[12] | head[13] << 8;
		width = head[16] | head[17] << 8;
		numLevels = head[28];
	}
	else
	{
		Image image(name);
		width = image.m_width;
		height = image.m_height;
	}
	g_renderDevice->FitTextureSize(&width, &height, (flags & TEXTURE_ONE_LEVEL) || numLevels == 1 ? 0 : 2, flags);
}
}

void PortLoadMaps(IDirect3DTexture9 *texture, const char *name)
{
	TextureMaps maps;
	IDirect3DTexture9 *result;
	if (strlen(name) <= 4 || (GetPortOption(OPTION_MATERIALS) <= 0.0f && !g_direct3DDevice->HasOwnWorld()) || !ReadPlayersMaps(name, maps))
		return;
	if (FAILED(g_direct3DDevice->CreateTexture(maps.m_width, maps.m_height, maps.m_numLevels, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &result, NULL)))
	{
		fprintf(stderr, "no memory for the maps of %s\n", name);
		return;
	}
	const unsigned char *from = &maps.m_pixels[0];
	for (unsigned int i = 0; i < maps.m_numLevels; i++)
	{
		unsigned int pitch = max(maps.m_width >> i, 1u) * 4, height = max(maps.m_height >> i, 1u);
		D3DLOCKED_RECT locked;
		result->LockRect(i, &locked, NULL, 0);
		for (unsigned int row = 0; row < height; row++, from += pitch)
			memcpy((unsigned char *)locked.pBits + row * locked.Pitch, from, pitch);
		result->UnlockRect(i);
	}
	if (getenv("FLATOUT_LIST_TEXTURES"))
		fprintf(stderr, "maps for %s, %u x %u:%s%s\n", name, maps.m_width, maps.m_height, maps.m_kinds & MATERIAL_HAS_NORMALS ? " normals" : "", maps.m_kinds & MATERIAL_HAS_ROUGHNESS ? " roughness" : "");
	texture->m_maps = result;
	texture->m_material |= maps.m_kinds;
}

Texture *PortLoadTexture(Texture *texture, const char *name, int flags)
{
	static const bool isListed = getenv("FLATOUT_LIST_TEXTURES") != NULL;
	TextureFile file;
	bool isThere = strlen(name) > 4 && ReadPlayersTexture(name, file);
	if (!isThere && !isListed)
		return NULL;
	unsigned int width, height;
	GetOwnSize(name, flags, width, height);
	if (isListed)
		fprintf(stderr, "texture %.*s.dds, %u x %u%s\n", (int)strlen(name) - 4, name, width, height, isThere ? ", from the player" : "");
	if (!isThere)
		return NULL;

	static const int formats[] = { FORMAT_X8R8G8B8, FORMAT_A8R8G8B8, FORMAT_DXT1, FORMAT_DXT3, FORMAT_DXT5 };
	int format = formats[file.m_format];
	DeviceTexture *result = (DeviceTexture *)texture;
	if (!result)
	{
		result = new DeviceTexture(name, flags);
		g_deviceTextures.Add(result);
	}
	if (FAILED(result->Create(format, file.m_width, file.m_height, (flags & TEXTURE_ONE_LEVEL) ? 1 : 0, 0, D3DPOOL_MANAGED)))
	{
		fprintf(stderr, "no memory for the texture %s\n", name);
		if (!texture)
			result->Release();
		return NULL;
	}
	const unsigned char *data = file.m_data;
	for (unsigned int i = 0; i < result->m_numLevels; i++)
	{
		LockedTexture locked;
		if (i < file.m_numLevels)
		{
			unsigned int pitch = file.GetPitch(i);
			result->Lock(0, i, &locked, NULL, 0);
			for (unsigned int row = 0; row < file.GetSize(i) / pitch; row++)
				memcpy(locked.m_bits + row * locked.m_pitch, data + row * pitch, pitch);
			result->Unlock(0, i);
			data += file.GetSize(i);
		}
		else
		{
			// Made from the one before
			RECT rect = { 0, 0, (LONG)file.GetWidth(i - 1), (LONG)file.GetHeight(i - 1) };
			result->Lock(0, i - 1, &locked, NULL, D3DLOCK_READONLY);
			result->Load(0, i, NULL, locked.m_bits, format, locked.m_pitch, &rect);
			result->Unlock(0, i - 1);
		}
	}
	result->m_flags = TEXTURE_LOADED | TEXTURE_FILLED;
	result->m_width = width;
	result->m_height = height;
	return result;
}
