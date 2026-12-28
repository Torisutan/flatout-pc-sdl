// Makes the pictures of the game ready for the PSP, for --psp-data.
#ifndef __PSP__
#include "PspPicture.h"

namespace
{
struct Color { float m_c[4]; };
float GetDifference(const Color &a, const Color &b)
{
	float sum = 0.0f;
	for (int k = 0; k < 4; k++)
		sum += (a.m_c[k] - b.m_c[k]) * (a.m_c[k] - b.m_c[k]);
	return sum;
}
unsigned int FindNearest(const std::vector<Color> &palette, const Color &color)
{
	unsigned int best = 0;
	float least = 1e30f;
	for (unsigned int i = 0; i < palette.size(); i++)
	{
		const float difference = GetDifference(palette[i], color);
		if (difference < least)
		{
			least = difference;
			best = i;
		}
	}
	return best;
}
// The group with the largest differences is split until there are enough, then the colors move to the middle of what is closest to them.
// Returns the mean difference squared of a pixel
float FindPalette(const std::vector<Color> &pixels, unsigned int number, std::vector<Color> &palette)
{
	struct Group { std::vector<unsigned int> m_pixels; Color m_mean; float m_error; int m_axis; };
	auto measure = [&](Group &group)
	{
		double sums[4] = {}, squares[4] = {};
		for (unsigned int i : group.m_pixels)
			for (int k = 0; k < 4; k++)
			{
				sums[k] += pixels[i].m_c[k];
				squares[k] += pixels[i].m_c[k] * pixels[i].m_c[k];
			}
		group.m_error = 0.0f;
		float most = -1.0f;
		for (int k = 0; k < 4; k++)
		{
			group.m_mean.m_c[k] = (float)(sums[k] / group.m_pixels.size());
			const float error = (float)(squares[k] - sums[k] * sums[k] / group.m_pixels.size());
			group.m_error += error;
			if (error > most)
			{
				most = error;
				group.m_axis = k;
			}
		}
	};
	std::vector<Group> groups(1);
	for (unsigned int i = 0; i < pixels.size(); i++)
		groups[0].m_pixels.push_back(i);
	measure(groups[0]);
	while (groups.size() < number)
	{
		unsigned int worst = 0;
		for (unsigned int i = 1; i < groups.size(); i++)
			if (groups[i].m_error > groups[worst].m_error)
				worst = i;
		if (groups[worst].m_error < 0.5f)
			break;
		Group low, high;
		const int axis = groups[worst].m_axis;
		for (unsigned int i : groups[worst].m_pixels)
			(pixels[i].m_c[axis] <= groups[worst].m_mean.m_c[axis] ? low : high).m_pixels.push_back(i);
		if (low.m_pixels.empty() || high.m_pixels.empty())
			break;
		measure(low);
		measure(high);
		groups[worst] = low;
		groups.push_back(high);
	}
	palette.clear();
	for (const Group &group : groups)
		palette.push_back(group.m_mean);
	double error = 0.0;
	for (int round = 0; round < 6; round++)
	{
		std::vector<double> sums(palette.size() * 5);
		error = 0.0;
		for (const Color &pixel : pixels)
		{
			const unsigned int best = FindNearest(palette, pixel);
			error += GetDifference(palette[best], pixel);
			for (int k = 0; k < 4; k++)
				sums[best * 5 + k] += pixel.m_c[k];
			sums[best * 5 + 4]++;
		}
		for (unsigned int i = 0; i < palette.size() && round < 5; i++)
			for (int k = 0; k < 4 && sums[i * 5 + 4]; k++)
				palette[i].m_c[k] = (float)(sums[i * 5 + k] / sums[i * 5 + 4]);
	}
	return (float)(error / pixels.size());
}

// levels: the place of each in the file, the first is the one that the chip gets. False: it stays DXT
bool PackPalette(PackedPicture &picture, const char *file, unsigned int size, D3DFORMAT format, unsigned int unit, unsigned int place, unsigned int width, unsigned int height, unsigned int numLevels)
{
	enum { MOST_LEVELS = 8, FINE = 40 };		// FINE: a mean difference of 3 of 255 in red, green, blue and alpha looks like the original
	if (min(width, height) < 16)
		return false;
	std::vector<std::vector<unsigned char>> levels;
	std::vector<Color> colors;
	unsigned int w = width, h = height;
	for (; levels.size() < numLevels && levels.size() < MOST_LEVELS && min(w, h) >= 4; w /= 2, h /= 2)
	{
		const unsigned int length = w / 4 * (h / 4) * unit;
		if (size < place + length)
			break;
		levels.emplace_back();
		DecodePicture(file + place, format, w / 4 * unit, w, h, NULL, levels.back());
		for (unsigned int i = 0; i < w * h; i++)
			colors.push_back({ { (float)levels.back()[i * 4], (float)levels.back()[i * 4 + 1], (float)levels.back()[i * 4 + 2], (float)levels.back()[i * 4 + 3] } });
		place += length;
	}
	if (levels.empty())
		return false;
	std::vector<Color> palette;
	int kind = PICTURE_CLUT4;
	if (FindPalette(colors, 16, palette) > FINE)
	{
		kind = PICTURE_CLUT8;
		FindPalette(colors, 256, palette);
	}
	const Color *color = colors.data();
	w = width;
	h = height;
	for (unsigned int level = 0; level < levels.size(); level++, w /= 2, h /= 2)
	{
		const unsigned int start = picture.m_data.size(), row = GetLevelRow(kind, w) / (kind == PICTURE_CLUT4 ? 2 : 1);		// in bytes
		picture.m_data.resize(start + GetLevelSize(kind, w, h));
		for (unsigned int y = 0; y < h; y++)
			for (unsigned int x = 0; x < w; x++)
			{
				const unsigned int number = FindNearest(palette, *color++), byte = kind == PICTURE_CLUT4 ? x / 2 : x;
				char &to = picture.m_data[start + y / 8 * row * 8 + byte / 16 * 128 + y % 8 * 16 + byte % 16];
				to = (char)(kind == PICTURE_CLUT4 ? to | number << x % 2 * 4 : number);
			}
	}
	palette.resize(kind == PICTURE_CLUT4 ? 16 : 256);
	for (const Color &entry : palette)
		for (int k = 0; k < 4; k++)
			picture.m_data.push_back((char)(unsigned char)(entry.m_c[k] + 0.5f));
	picture.m_width = width;
	picture.m_height = height;
	picture.m_format = kind | levels.size() << 8;
	return true;
}
}

unsigned int PortPackPicture(const char *file, unsigned int size, bool hasWhole, char *to, unsigned int room)
{
	unsigned int header[READY_HEADER / 4];
	if (size < READY_HEADER)
		return 0;
	memcpy(header, file, READY_HEADER);
	const unsigned int height = header[3], width = header[4], numLevels = max(header[7], 1u), code = header[21];
	const D3DFORMAT format = code == 0x31545844 ? D3DFMT_DXT1 : code == 0x33545844 ? D3DFMT_DXT3 : code == 0x35545844 ? D3DFMT_DXT5 : D3DFMT_UNKNOWN;
	if (header[0] != 0x20534444 || format == D3DFMT_UNKNOWN || header[28] & 0x200 || !IsPowerOfTwo(width) || !IsPowerOfTwo(height) || width < 4 || height < 4)
		return 0;		// the bit is that of a cube
	const unsigned int unit = format == D3DFMT_DXT1 ? 8 : 16, biggest = max(width, height), limit = biggest >= 2048 ? LARGEST_MAP : LARGEST_TEXTURE;
	std::vector<char> bytes;
	ReadyPicture ready[2] = {};
	for (int k = 0; k < 2; k++)
	{
		if (k ? !hasWhole && numLevels > 1 : numLevels == 1)
			continue;
		unsigned int level = 0, place = READY_HEADER, w = width, h = height;
		for (; !k && max(w, h) > limit; level++)
		{
			place += max(w / 4, 1u) * max(h / 4, 1u) * unit;
			w = max(w / 2, 1u);
			h = max(h / 2, 1u);
		}
		const unsigned int length = max(w / 4, 1u) * max(h / 4, 1u) * unit;
		if (level >= numLevels || size < place + length)
			continue;
		PackedPicture picture;
		if (!k && max(w, h) <= LARGEST_TEXTURE && PackPalette(picture, file, size, format, unit, place, w, h, numLevels - level))
			;
		else if (max(w, h) <= (level ? LARGEST_MAP : LARGEST_TEXTURE) && min(w, h) >= 4)
		{
			picture.m_data.assign(file + place, file + place + length);
			picture.m_width = w;
			picture.m_height = h;
			picture.m_format = format == D3DFMT_DXT1 ? PICTURE_DXT1 : format == D3DFMT_DXT3 ? PICTURE_DXT3 : PICTURE_DXT5;
		}
		else
			ShrinkPicture(picture, file + place, format, true, max(w / 4, 1u) * unit, w, h, NULL, NULL);
		ready[k].m_offset = READY_START + bytes.size();
		ready[k].m_size = picture.m_data.size();
		ready[k].m_smallSize = picture.m_small.size();
		ready[k].m_width = picture.m_width;
		ready[k].m_height = picture.m_height;
		ready[k].m_format = picture.m_format;
		bytes.insert(bytes.end(), picture.m_data.begin(), picture.m_data.end());
		bytes.insert(bytes.end(), picture.m_small.begin(), picture.m_small.end());
	}
	if (bytes.empty())
		return 0;
	if (READY_START + bytes.size() <= room)
	{
		memcpy(to, file, READY_HEADER);
		memcpy(to + READY_HEADER, ready, sizeof(ready));
		memcpy(to + READY_START, bytes.data(), bytes.size());
	}
	return READY_START + bytes.size();
}
#endif
