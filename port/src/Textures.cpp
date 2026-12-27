// Reads the textures that the player has put into the folder "Textures". They come from anywhere, so nothing in them is trusted.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include "Pictures.h"
#include "Port.h"
#include "System.h"
#include "../include/materials.h"
#include "../include/textures.h"

static const unsigned int HEADER = 128, LARGEST = 4096;

unsigned int TextureFile::GetPitch(unsigned int level) const
{
	unsigned int width = GetWidth(level);
	return m_format <= BGRA ? width * 4 : (width + 3) / 4 * (m_format == DXT1 ? 8 : 16);
}
unsigned int TextureFile::GetSize(unsigned int level) const
{
	return GetPitch(level) * (m_format <= BGRA ? GetHeight(level) : (GetHeight(level) + 3) / 4);
}

static unsigned int GetWord(const std::vector<unsigned char> &data, size_t place)
{
	return data[place] | data[place + 1] << 8 | data[place + 2] << 16 | (unsigned int)data[place + 3] << 24;
}
static bool IsPowerOfTwo(unsigned int number) { return number && !(number & (number - 1)); }

bool ParseTexture(std::vector<unsigned char> &data, TextureFile &file, const char *&problem)
{
	problem = "is no DDS file";
	if (data.size() < HEADER || memcmp(data.data(), "DDS ", 4) || GetWord(data, 4) != 124)
		return false;
	file.m_height = GetWord(data, 12);
	file.m_width = GetWord(data, 16);
	file.m_numLevels = GetWord(data, 28);
	problem = "needs a width and height of 4, 8, 16 and so on up to 4096";
	if (!IsPowerOfTwo(file.m_width) || !IsPowerOfTwo(file.m_height) || file.m_width < 4 || file.m_height < 4 || file.m_width > LARGEST || file.m_height > LARGEST)
		return false;
	problem = "is a cube or has a depth";
	if (GetWord(data, 112) & (0x200 | 0x200000))
		return false;

	unsigned int flags = GetWord(data, 80);
	bool isRgba = false;
	problem = "has another format than DXT1, DXT3, DXT5 or 32 bits without compression";
	if (flags & 4)
	{
		if (!memcmp(&data[84], "DXT1", 4))
			file.m_format = TextureFile::DXT1;
		else if (!memcmp(&data[84], "DXT3", 4))
			file.m_format = TextureFile::DXT3;
		else if (!memcmp(&data[84], "DXT5", 4))
			file.m_format = TextureFile::DXT5;
		else
			return false;
	}
	else
	{
		unsigned int red = GetWord(data, 92), green = GetWord(data, 96), blue = GetWord(data, 100);
		isRgba = red == 0xFF && blue == 0xFF0000;
		if (GetWord(data, 88) != 32 || green != 0xFF00 || (!isRgba && (red != 0xFF0000 || blue != 0xFF)))
			return false;
		file.m_format = (flags & 1) && GetWord(data, 104) == 0xFF000000 ? TextureFile::BGRA : TextureFile::BGRX;
	}

	unsigned int most = 1;
	while (file.m_width >> most || file.m_height >> most)
		most++;
	if (!file.m_numLevels)
		file.m_numLevels = 1;
	if (file.m_numLevels > most)
		file.m_numLevels = most;
	size_t size = 0;
	for (unsigned int i = 0; i < file.m_numLevels; i++)
		size += file.GetSize(i);
	problem = "is too short";
	if (data.size() - HEADER < size)
		return false;
	for (size_t i = HEADER; isRgba && i < HEADER + size; i += 4)
		std::swap(data[i], data[i + 2]);
	file.m_data = &data[HEADER];
	return true;
}

// ending: of the name, before ".dds"
static bool ReadPlayersFile(const char *name, const char *ending, std::vector<unsigned char> &data, TextureFile &file)
{
	static const bool exists = [] { struct stat status; return !stat(FindPath("Textures").c_str(), &status) && S_ISDIR(status.st_mode); }();
	if (!exists)
		return false;
	std::string path = FindPath((std::string("Textures/") + name).c_str());
	size_t dot = path.rfind('.');
	if (path.find("..") != std::string::npos || dot == std::string::npos || path.find('/', dot) != std::string::npos)
		return false;
	path = FindPath((path.substr(0, dot) + ending + ".dds").c_str());
	FILE *stream = fopen(path.c_str(), "rb");
	if (!stream)
		return false;
	const char *problem = "cannot be read";
	const long longest = HEADER + LARGEST * LARGEST * 4 / 3 * 4 + 64;
	long size = fseek(stream, 0, SEEK_END) ? -1 : ftell(stream);
	bool good = size >= 0 && size <= longest && !fseek(stream, 0, SEEK_SET);
	if (good)
	{
		data.resize(size);
		good = fread(data.data(), 1, size, stream) == (size_t)size && ParseTexture(data, file, problem);
	}
	fclose(stream);
	if (!good)
		fprintf(stderr, "texture %s %s\n", path.c_str(), problem);
	return good;
}

bool ReadPlayersTexture(const char *name, TextureFile &file)
{
	static std::vector<unsigned char> data;
	return ReadPlayersFile(name, "", data, file);
}

bool ReadPlayersMaps(const char *name, TextureMaps &maps)
{
	struct Map
	{
		TextureFile m_file;
		std::vector<unsigned char> m_pixels;
		// Between the pixels, when the other map is larger. The picture repeats
		float Get(float x, float y, int channel) const
		{
			int left = (int)floorf(x), top = (int)floorf(y);
			float right = x - left, low = y - top, sum = 0.0f;
			for (int i = 0; i < 4; i++)
			{
				unsigned int column = (left + (i & 1)) & (m_file.m_width - 1), row = (top + (i >> 1)) & (m_file.m_height - 1);
				sum += m_pixels[(row * m_file.m_width + column) * 4 + channel] * (i & 1 ? right : 1.0f - right) * (i >> 1 ? low : 1.0f - low);
			}
			return sum;
		}
	} read[2];
	static const char *const endings[] = { "_normal", "_roughness" };
	static const D3DFORMAT formats[] = { D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_DXT1, D3DFMT_DXT3, D3DFMT_DXT5 };
	maps.m_kinds = 0;
	maps.m_width = maps.m_height = 1;
	for (int i = 0; i < 2; i++)
	{
		Map &map = read[i];
		std::vector<unsigned char> data;
		if (!ReadPlayersFile(name, endings[i], data, map.m_file))
			continue;
		maps.m_kinds |= i ? MATERIAL_HAS_ROUGHNESS : MATERIAL_HAS_NORMALS;
		maps.m_width = max(maps.m_width, map.m_file.m_width);
		maps.m_height = max(maps.m_height, map.m_file.m_height);
		DecodePicture(map.m_file.m_data, formats[map.m_file.m_format], map.m_file.GetPitch(0), map.m_file.m_width, map.m_file.m_height, NULL, map.m_pixels);
	}
	if (!maps.m_kinds)
		return false;

	maps.m_numLevels = 1;
	size_t size = maps.m_width * maps.m_height * 4;
	for (; maps.m_width >> maps.m_numLevels || maps.m_height >> maps.m_numLevels; maps.m_numLevels++)
		size += max(maps.m_width >> maps.m_numLevels, 1u) * max(maps.m_height >> maps.m_numLevels, 1u) * 4;
	maps.m_pixels.assign(size, 255);
	unsigned char *to = maps.m_pixels.data();
	for (unsigned int y = 0; y < maps.m_height; y++)
	{
		for (unsigned int x = 0; x < maps.m_width; x++, to += 4)
		{
			to[1] = to[2] = 128;
			for (int i = 0; i < 2; i++)
			{
				const Map &map = read[i];
				if (map.m_pixels.empty())
					continue;
				float atX = (x + 0.5f) * map.m_file.m_width / maps.m_width - 0.5f, atY = (y + 0.5f) * map.m_file.m_height / maps.m_height - 0.5f;
				if (i)
					to[0] = (unsigned char)(map.Get(atX, atY, 0) + 0.5f);
				else
				{
					to[2] = (unsigned char)(map.Get(atX, atY, 0) + 0.5f);
					to[1] = (unsigned char)(map.Get(atX, atY, 1) + 0.5f);
				}
			}
		}
	}
	// Each of the smaller ones from the one before. The middle of normals is flatter, as a bumpy surface is from far away
	const unsigned char *from = maps.m_pixels.data();
	for (unsigned int level = 1; level < maps.m_numLevels; level++)
	{
		unsigned int fromWidth = max(maps.m_width >> (level - 1), 1u), fromHeight = max(maps.m_height >> (level - 1), 1u), width = max(fromWidth / 2, 1u), height = max(fromHeight / 2, 1u);
		unsigned int right = fromWidth > 1 ? 4 : 0, down = fromHeight > 1 ? fromWidth * 4 : 0;
		for (unsigned int y = 0; y < height; y++)
		{
			for (unsigned int x = 0; x < width; x++, to += 4)
			{
				const unsigned char *corner = from + y * (down ? 2 : 1) * fromWidth * 4 + x * (right ? 2 : 1) * 4;
				for (int c = 0; c < 4; c++)
					to[c] = (unsigned char)((corner[c] + corner[c + right] + corner[c + down] + corner[c + right + down] + 2) / 4);
			}
		}
		from += fromWidth * fromHeight * 4;
	}
	return true;
}
