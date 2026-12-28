// Pictures as the PSP draws them. Its renderer makes them out of those of the game, and --psp-data does the same on a PC before, as it takes the PSP seconds
#ifndef PORT_PSPPICTURE_H
#define PORT_PSPPICTURE_H

#include <algorithm>
#include <cstring>
#include <vector>
#include "Pictures.h"
#include "psppicture.h"

enum { LARGEST_TEXTURE = 64, LARGEST_MAP = 512, LARGEST_PICTURE = 256, SMALLEST_HALVED = 32 << 10 };
enum { PICTURE_4444 = 2, PICTURE_CLUT4 = 4, PICTURE_CLUT8, PICTURE_DXT1 = 8, PICTURE_DXT3, PICTURE_DXT5 };		// numbers of the chip

// Pictures with a palette have smaller levels as well, one after the other, and then the palette with 32 bits a color. m_format holds the number of levels
// from bit 8 on. The chip reads blocks of 16 bytes and 8 rows, which it keeps as they are. DXT gets four to eight times as large there: on a PSP-1000
// 64 x 64 pixels of it take 3 times as long as with a palette, and 28 times when they are far away and have no smaller levels
inline unsigned int GetLevelRow(int format, unsigned int width) { return max(format == PICTURE_CLUT4 ? 32u : 16u, width); }		// in pixels
inline unsigned int GetLevelSize(int format, unsigned int width, unsigned int height) { return GetLevelRow(format, width) * max(8u, height) / (format == PICTURE_CLUT4 ? 2 : 1); }

struct PackedPicture
{
	std::vector<char> m_data, m_small;	// the small one has half the width and height
	int m_width, m_height, m_format;
};

// 16 pixels as a block of DXT5: the darkest and the brightest color and alpha, and for each pixel what is closest between them
inline void PackBlock(const unsigned char *pixels, int width, unsigned char *block)
{
	int least[4] = { 255, 255, 255, 255 }, most[4] = { 0, 0, 0, 0 };
	for (int i = 0; i < 16; i++)
	{
		const unsigned char *pixel = pixels + (i / 4 * width + i % 4) * 4;
		for (int k = 0; k < 4; k++)
			if (k == 3 || pixel[3])		// the color of what cannot be seen does not matter
			{
				least[k] = min(least[k], (int)pixel[k]);
				most[k] = max(most[k], (int)pixel[k]);
			}
	}
	if (most[3] == 0)
		least[0] = least[1] = least[2] = 0;
	// Whether red and blue get brighter where green does. If not, their ends change places
	int middle[3], turns[3] = { 0, 0, 0 };
	for (int k = 0; k < 3; k++)
		middle[k] = (least[k] + most[k]) / 2;
	for (int i = 0; i < 16; i++)
	{
		const unsigned char *pixel = pixels + (i / 4 * width + i % 4) * 4;
		if (pixel[3])
			for (int k = 0; k < 3; k += 2)
				turns[k] += (pixel[k] - middle[k]) * (pixel[1] - middle[1]);
	}
	for (int k = 0; k < 3; k += 2)
		if (turns[k] < 0)
			std::swap(least[k], most[k]);
	unsigned int first = (most[0] * 31 + 127) / 255 << 11 | (most[1] * 63 + 127) / 255 << 5 | (most[2] * 31 + 127) / 255;
	unsigned int second = (least[0] * 31 + 127) / 255 << 11 | (least[1] * 63 + 127) / 255 << 5 | (least[2] * 31 + 127) / 255;
	if (first < second)
	{
		std::swap(first, second);
		for (int k = 0; k < 3; k++)
			std::swap(least[k], most[k]);
	}
	int length = 0, range = most[3] - least[3];
	for (int k = 0; k < 3; k++)
		length += (most[k] - least[k]) * (most[k] - least[k]);
	unsigned int colors = 0;
	unsigned long long alphas = 0;
	for (int i = 0; i < 16; i++)
	{
		const unsigned char *pixel = pixels + (i / 4 * width + i % 4) * 4;
		int along = 0;
		for (int k = 0; k < 3; k++)
			along += (pixel[k] - least[k]) * (most[k] - least[k]);
		int step = first == second || !length ? 3 : max(0, min(3, (along * 6 + length) / (length * 2)));		// 0: least, 3: most
		colors |= (unsigned int)(step == 3 ? 0 : step == 0 ? 1 : step == 2 ? 2 : 3) << i * 2;
		step = range ? ((pixel[3] - least[3]) * 14 + range) / (range * 2) : 7;
		alphas |= (unsigned long long)(step == 7 ? 0 : step == 0 ? 1 : 8 - step) << i * 3;
	}
	alphas = alphas << 16 | least[3] << 8 | most[3];
	memcpy(block, &alphas, 8);
	first |= second << 16;
	memcpy(block + 8, &first, 4);
	memcpy(block + 12, &colors, 4);
}

inline bool IsPowerOfTwo(UINT number) { return !(number & (number - 1)); }
inline UINT GetNearPowerOfTwo(UINT number)		// up to the largest that the chip can draw
{
	UINT power = 1;
	while (power < 512 && power * 3 / 2 <= number)
		power *= 2;
	return power;
}

// Without the alpha a block is one of DXT1, which takes half as much. There the order of the two colors tells whether the last one is clear
inline std::vector<char> LeaveOutAlpha(const std::vector<char> &data)
{
	std::vector<char> plain(data.size() / 2);
	for (size_t i = 0; i + 16 <= data.size(); i += 16)
	{
		unsigned int block[2];
		memcpy(block, &data[i + 8], 8);
		unsigned int first = block[0] & 0xFFFF, second = block[0] >> 16;
		if (first < second)
		{
			block[0] = second | first << 16;
			block[1] ^= 0x55555555;
		}
		else if (first == second)
			block[1] = 0;
		memcpy(&plain[i / 2], block, 8);
	}
	return plain;
}
// A picture with one level, for the menu or the displays: with 256 pixels at most and packed. read: where it comes from, when it is not in the memory
inline void ShrinkPicture(PackedPicture &picture, const char *memory, D3DFORMAT format, bool isCompressed, UINT pitch, UINT fullWidth, UINT fullHeight, ReadBytes read, void *file)
{
	std::vector<unsigned char> pixels;
	std::vector<char> blocks;		// those that are decoded at a time
	int step = 1;
	while (max(fullWidth, fullHeight) / step > LARGEST_PICTURE)
		step *= 2;
	// One that fills the screen has its size, and the chip only knows powers of two
	const bool isStretched = !isCompressed && !(IsPowerOfTwo(fullWidth) && IsPowerOfTwo(fullHeight));
	if (isStretched)
		step = 1;
	UINT width = isStretched ? GetNearPowerOfTwo(fullWidth) : max(fullWidth / step, 1u), height = isStretched ? GetNearPowerOfTwo(fullHeight) : max(fullHeight / step, 1u);
	// Packed again a picture takes half as much
	bool isPacked = !(width % 4) && !(height % 4);		// a block has 4 x 4 pixels
	std::vector<unsigned char> rows(isPacked ? width * 16 : 0);
	const bool hasSmall = isPacked && width * height >= SMALLEST_HALVED && !(width % 8) && !(height % 8);
	std::vector<unsigned char> smallRows(hasSmall ? width * 8 : 0);
	picture.m_small.resize(hasSmall ? width * height / 4 : 0);
	picture.m_data.resize(width * height * (isPacked ? 1 : 2));
	unsigned short *to = (unsigned short *)picture.m_data.data();
	int strip = max(step, 4);		// rows that are decoded at a time
	bool isOpaque = true;
	for (UINT y = 0; y < height; y++)
	{
		UINT down = 0;		// how far it is to the next row and pixel, in 256 parts
		if (isStretched)
		{
			const UINT place = min(y * 256 * fullHeight / height, (fullHeight - 1) * 256);
			down = place % 256;
			DecodePicture(memory + place / 256 * pitch, format, pitch, fullWidth, min(2u, fullHeight - place / 256), NULL, pixels);
		}
		else if (read && !(y * step % strip))
		{
			blocks.resize(strip / 4 * pitch);
			read(file, blocks.data(), blocks.size());
			DecodePicture(blocks.data(), format, pitch, fullWidth, strip, NULL, pixels);
		}
		else if (!(y * step % strip))
			DecodePicture(memory + y * step / (isCompressed ? 4 : 1) * pitch, format, pitch, fullWidth, min(strip, fullHeight), NULL, pixels);
		for (UINT x = 0; x < width; x++)
		{
			unsigned int sums[4] = { 0, 0, 0, 0 };
			if (isStretched)
			{
				const UINT place = min(x * 256 * fullWidth / width, (fullWidth - 1) * 256), right = place % 256;
				const unsigned char *from = &pixels[place / 256 * 4], *next = from + (right ? 4 : 0);
				const UINT below = down ? fullWidth * 4 : 0;
				for (int k = 0; k < 4; k++)
					sums[k] = ((from[k] * (256 - right) + next[k] * right) * (256 - down) + (from[below + k] * (256 - right) + next[below + k] * right) * down) >> 16;
			}
			else for (int j = 0; j < step; j++)
			{
				const unsigned char *from = &pixels[((y * step % strip + j) * fullWidth + x * step) * 4];
				for (int i = 0; i < step * 4; i++)
					sums[i & 3] += from[i];
			}
			int whole = step * step;
			isOpaque = isOpaque && sums[3] == 255u * whole;
			if (isPacked)
				for (int k = 0; k < 4; k++)
					rows[(y % 4 * width + x) * 4 + k] = sums[k] / whole;
			else
				*to++ = sums[0] / whole >> 4 | (sums[1] / whole >> 4) << 4 | (sums[2] / whole >> 4) << 8 | (sums[3] / whole >> 4) << 12;
		}
		if (hasSmall && y % 2)
		{
			const unsigned char *last = &rows[y % 4 * width * 4], *before = last - width * 4;
			unsigned char *to = &smallRows[y / 2 % 4 * (width / 2) * 4];
			for (UINT i = 0; i < width * 2; i++)
			{
				UINT from = i / 4 * 8 + i % 4;
				to[i] = (before[from] + before[from + 4] + last[from] + last[from + 4]) / 4;
			}
			if (y % 8 == 7)
				for (UINT x = 0; x < width / 2; x += 4)
					PackBlock(&smallRows[x * 4], width / 2, (unsigned char *)&picture.m_small[(y / 8 * (width / 2) + x) * 4]);
		}
		if (isPacked && y % 4 == 3)
			for (UINT x = 0; x < width; x += 4)
				PackBlock(&rows[x * 4], width, (unsigned char *)&picture.m_data[(y / 4 * width + x) * 4]);
	}
	picture.m_width = width;
	picture.m_height = height;
	picture.m_format = !isPacked ? PICTURE_4444 : isOpaque ? PICTURE_DXT1 : PICTURE_DXT5;
	if (isPacked && isOpaque)
	{
		picture.m_data = LeaveOutAlpha(picture.m_data);
		picture.m_small = LeaveOutAlpha(picture.m_small);
	}
}

#endif
