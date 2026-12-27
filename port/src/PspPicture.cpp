// Makes the pictures of the game ready for the PSP, for --psp-data.
#ifndef __PSP__
#include "PspPicture.h"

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
		if (max(w, h) <= (level ? LARGEST_MAP : LARGEST_TEXTURE) && min(w, h) >= 4)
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
