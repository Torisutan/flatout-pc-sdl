// Reads the textures that the player has put into the folder "Textures". They come from anywhere, so nothing in them is trusted.
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include "Port.h"
#include "System.h"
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

bool ReadPlayersTexture(const char *name, TextureFile &file)
{
	static const bool exists = [] { struct stat status; return !stat(FindPath("Textures").c_str(), &status) && S_ISDIR(status.st_mode); }();
	if (!exists)
		return false;
	std::string path = FindPath((std::string("Textures/") + name).c_str());
	size_t dot = path.rfind('.');
	if (path.find("..") != std::string::npos || dot == std::string::npos || path.find('/', dot) != std::string::npos)
		return false;
	path = FindPath((path.substr(0, dot) + ".dds").c_str());
	FILE *stream = fopen(path.c_str(), "rb");
	if (!stream)
		return false;
	static std::vector<unsigned char> data;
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
