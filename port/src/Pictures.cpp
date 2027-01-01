// Copies between picture formats, the part of D3DX that is not about effects. Everything goes through 8 bits per channel.
#include <math.h>
#include <stdio.h>
#include <vector>
#include <d3dx9.h>
#include "Pictures.h"

typedef unsigned char Byte;

static unsigned int Read16(const Byte *p) { return p[0] | p[1] << 8; }
static void Write16(Byte *p, unsigned int value) { p[0] = value; p[1] = value >> 8; }
// A channel with fewer bits to 8, the highest value becomes 255
static inline __attribute__((always_inline)) Byte Widen(unsigned int value, int bits) { unsigned int highest = (1 << bits) - 1; return ((value & highest) * 255 + highest / 2) / highest; }
static unsigned int Narrow(Byte value, int bits) { return (value * ((1 << bits) - 1) + 127) / 255; }

static void DecodeColors(const Byte *block, bool fourColors, Byte (&colors)[4][4])
{
	unsigned int first = Read16(block), second = Read16(block + 2);
	unsigned int values[2] = { first, second };
	for (int i = 0; i < 2; i++)
	{
		colors[i][0] = Widen(values[i] >> 11, 5);
		colors[i][1] = Widen(values[i] >> 5, 6);
		colors[i][2] = Widen(values[i], 5);
	}
	colors[0][3] = colors[1][3] = colors[2][3] = colors[3][3] = 255;
	for (int c = 0; c < 3; c++)
	{
		if (fourColors || first > second)
		{
			colors[2][c] = (2 * colors[0][c] + colors[1][c] + 1) / 3;
			colors[3][c] = (colors[0][c] + 2 * colors[1][c] + 1) / 3;
		}
		else
		{
			colors[2][c] = (colors[0][c] + colors[1][c]) / 2;
			colors[3][c] = 0;
			colors[3][3] = 0;
		}
	}
}

static void DecodeAlphas(const Byte *block, Byte (&alphas)[8])
{
	alphas[0] = block[0];
	alphas[1] = block[1];
	bool eight = block[0] > block[1];
	for (int i = 2; i < 8; i++)
		alphas[i] = eight ? ((8 - i) * block[0] + (i - 1) * block[1] + 3) / 7 : i < 6 ? ((6 - i) * block[0] + (i - 1) * block[1] + 2) / 5 : i == 6 ? 0 : 255;
}

static void DecodeBlock(const Byte *block, D3DFORMAT format, Byte (&pixels)[16][4])
{
	Byte colors[4][4];
	const Byte *colorBlock = format == D3DFMT_DXT1 ? block : block + 8;
	DecodeColors(colorBlock, format != D3DFMT_DXT1, colors);
	unsigned int bits = Read16(colorBlock + 4) | Read16(colorBlock + 6) << 16;
	for (int i = 0; i < 16; i++)
		memcpy(pixels[i], colors[bits >> 2 * i & 3], 4);
	if (format == D3DFMT_DXT2 || format == D3DFMT_DXT3)
	{
		for (int i = 0; i < 16; i++)
			pixels[i][3] = (block[i / 2] >> (i & 1) * 4 & 15) * 17;
	}
	else if (format == D3DFMT_DXT4 || format == D3DFMT_DXT5)
	{
		Byte alphas[8];
		DecodeAlphas(block, alphas);
		unsigned long long indices = 0;
		for (int i = 0; i < 6; i++)
			indices |= (unsigned long long)block[2 + i] << 8 * i;
		for (int i = 0; i < 16; i++)
			pixels[i][3] = alphas[indices >> 3 * i & 7];
	}
}

// The nearest of the colors for each pixel, two bits each. Returns the sum of the distances
static int ChooseColors(const Byte (&pixels)[16][4], const Byte *colorBlock, bool hasAlpha, unsigned int &bits)
{
	Byte colors[4][4];
	DecodeColors(colorBlock, hasAlpha, colors);
	int numColors = hasAlpha || Read16(colorBlock) > Read16(colorBlock + 2) ? 4 : 3, sum = 0;
	bits = 0;
	for (int i = 0; i < 16; i++)
	{
		int best = 0, bestDistance = 1 << 30;
		if (!hasAlpha && pixels[i][3] < 128)
		{
			bits |= 3u << 2 * i;
			continue;
		}
		for (int k = 0; k < numColors; k++)
		{
			int distance = 0;
			for (int c = 0; c < 3; c++)
				distance += (pixels[i][c] - colors[k][c]) * (pixels[i][c] - colors[k][c]);
			if (distance < bestDistance)
			{
				best = k;
				bestDistance = distance;
			}
		}
		bits |= (unsigned int)best << 2 * i;
		sum += bestDistance;
	}
	return sum;
}

static unsigned int PackColor(const float *color)
{
	Byte bytes[3];
	for (int c = 0; c < 3; c++)
		bytes[c] = (Byte)(max(0.0f, min(255.0f, color[c])) + 0.5f);
	return Narrow(bytes[0], 5) << 11 | Narrow(bytes[1], 6) << 5 | Narrow(bytes[2], 5);
}

// The two ends lie on the axis along which the colors differ most. Then they are moved to where the sum of the squares is the smallest for the
// colors chosen, as long as that helps
static void EncodeBlock(const Byte (&pixels)[16][4], D3DFORMAT format, Byte *block)
{
	bool hasAlpha = format != D3DFMT_DXT1, transparent = false;
	Byte *colorBlock = hasAlpha ? block + 8 : block;
	int low[4] = { 255, 255, 255, 255 }, high[4] = { 0, 0, 0, 0 }, count = 0;
	float middle[3] = { 0, 0, 0 };
	for (const Byte (&pixel)[4] : pixels)
	{
		low[3] = min(low[3], (int)pixel[3]);
		high[3] = max(high[3], (int)pixel[3]);
		if (!hasAlpha && pixel[3] < 128)
		{
			transparent = true;
			continue;
		}
		count++;
		for (int c = 0; c < 3; c++)
		{
			low[c] = min(low[c], (int)pixel[c]);
			high[c] = max(high[c], (int)pixel[c]);
			middle[c] += pixel[c];
		}
	}
	float ends[2][3] = {};
	if (count)
	{
		float matrix[3][3] = {}, axis[3];
		for (int c = 0; c < 3; c++)
		{
			middle[c] /= count;
			axis[c] = high[c] - low[c];
		}
		for (const Byte (&pixel)[4] : pixels)
		{
			for (int a = 0; a < 3 && (hasAlpha || pixel[3] >= 128); a++)
			{
				for (int b = 0; b < 3; b++)
					matrix[a][b] += (pixel[a] - middle[a]) * (pixel[b] - middle[b]);
			}
		}
		for (int step = 0; step < 8; step++)
		{
			float next[3], length = 0;
			for (int a = 0; a < 3; a++)
			{
				next[a] = matrix[a][0] * axis[0] + matrix[a][1] * axis[1] + matrix[a][2] * axis[2];
				length = max(length, fabsf(next[a]));
			}
			for (int a = 0; a < 3 && length > 0; a++)
				axis[a] = next[a] / length;
		}
		float square = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2], from = 0, to = 0;
		for (const Byte (&pixel)[4] : pixels)
		{
			if ((!hasAlpha && pixel[3] < 128) || square <= 0)
				continue;
			float place = ((pixel[0] - middle[0]) * axis[0] + (pixel[1] - middle[1]) * axis[1] + (pixel[2] - middle[2]) * axis[2]) / square;
			from = min(from, place);
			to = max(to, place);
		}
		for (int c = 0; c < 3; c++)
		{
			ends[0][c] = middle[c] + to * axis[c];
			ends[1][c] = middle[c] + from * axis[c];
		}
	}
	int bestSum = 1 << 30;
	for (int step = 0; step < 4; step++)
	{
		Byte tried[4];
		unsigned int first = PackColor(ends[0]), second = PackColor(ends[1]), bits;
		// The order says whether there is a transparent color
		if (transparent ? first > second : !hasAlpha && first < second)
			std::swap(first, second);
		Write16(tried, first);
		Write16(tried + 2, second);
		int sum = ChooseColors(pixels, tried, hasAlpha, bits);
		if (sum >= bestSum)
			break;
		bestSum = sum;
		memcpy(colorBlock, tried, 4);
		Write16(colorBlock + 4, bits);
		Write16(colorBlock + 6, bits >> 16);
		static const float shares[2][4] = { { 1, 0, 0.5f, 0 }, { 1, 0, 2 / 3.0f, 1 / 3.0f } };
		const float *share = shares[hasAlpha || first > second];
		float aa = 0, ab = 0, bb = 0, sums[2][3] = {};
		for (int i = 0; i < 16; i++)
		{
			if (!hasAlpha && pixels[i][3] < 128)
				continue;
			float x = share[bits >> 2 * i & 3], y = 1 - x;
			aa += x * x;
			ab += x * y;
			bb += y * y;
			for (int c = 0; c < 3; c++)
			{
				sums[0][c] += x * pixels[i][c];
				sums[1][c] += y * pixels[i][c];
			}
		}
		float determinant = aa * bb - ab * ab;
		if (fabsf(determinant) < 1e-4f)
			break;
		for (int c = 0; c < 3; c++)
		{
			ends[0][c] = (sums[0][c] * bb - sums[1][c] * ab) / determinant;
			ends[1][c] = (sums[1][c] * aa - sums[0][c] * ab) / determinant;
		}
	}
	if (format == D3DFMT_DXT2 || format == D3DFMT_DXT3)
	{
		for (int i = 0; i < 16; i += 2)
			block[i / 2] = Narrow(pixels[i][3], 4) | Narrow(pixels[i + 1][3], 4) << 4;
	}
	else if (hasAlpha)
	{
		block[0] = high[3];
		block[1] = low[3];
		Byte alphas[8];
		DecodeAlphas(block, alphas);
		unsigned long long indices = 0;
		for (int i = 0; i < 16; i++)
		{
			int best = 0;
			for (int k = 1; k < 8; k++)
			{
				if (abs(alphas[k] - pixels[i][3]) < abs(alphas[best] - pixels[i][3]))
					best = k;
			}
			indices |= (unsigned long long)best << 3 * i;
		}
		for (int i = 0; i < 6; i++)
			block[2 + i] = indices >> 8 * i;
	}
}

static void DecodePixel(const Byte *p, D3DFORMAT format, const PALETTEENTRY *palette, Byte *out)
{
	unsigned int value;
	out[3] = 255;
	switch (format)
	{
	case D3DFMT_A8R8G8B8:
		out[3] = p[3];	// falls through
	case D3DFMT_X8R8G8B8:
	case D3DFMT_R8G8B8:
		out[0] = p[2];
		out[1] = p[1];
		out[2] = p[0];
		break;
	case D3DFMT_R5G6B5:
		value = Read16(p);
		out[0] = Widen(value >> 11, 5);
		out[1] = Widen(value >> 5, 6);
		out[2] = Widen(value, 5);
		break;
	case D3DFMT_A1R5G5B5:
	case D3DFMT_X1R5G5B5:
		value = Read16(p);
		out[0] = Widen(value >> 10, 5);
		out[1] = Widen(value >> 5, 5);
		out[2] = Widen(value, 5);
		if (format == D3DFMT_A1R5G5B5)
			out[3] = value >> 15 ? 255 : 0;
		break;
	case D3DFMT_A4R4G4B4:
		value = Read16(p);
		out[0] = Widen(value >> 8, 4);
		out[1] = Widen(value >> 4, 4);
		out[2] = Widen(value, 4);
		out[3] = Widen(value >> 12, 4);
		break;
	case D3DFMT_A8:
		out[0] = out[1] = out[2] = 0;
		out[3] = p[0];
		break;
	case D3DFMT_P8:
		if (palette)
		{
			out[0] = palette[p[0]].peRed;
			out[1] = palette[p[0]].peGreen;
			out[2] = palette[p[0]].peBlue;
			break;
		}	// falls through
	default:
		out[0] = out[1] = out[2] = p[0];
		break;
	}
}

static void EncodePixel(const Byte *in, D3DFORMAT format, Byte *p)
{
	switch (format)
	{
	case D3DFMT_A8R8G8B8:
	case D3DFMT_X8R8G8B8:
		p[3] = format == D3DFMT_A8R8G8B8 ? in[3] : 255;	// falls through
	case D3DFMT_R8G8B8:
		p[0] = in[2];
		p[1] = in[1];
		p[2] = in[0];
		break;
	case D3DFMT_R5G6B5:
		Write16(p, Narrow(in[0], 5) << 11 | Narrow(in[1], 6) << 5 | Narrow(in[2], 5));
		break;
	case D3DFMT_A1R5G5B5:
	case D3DFMT_X1R5G5B5:
		Write16(p, (format == D3DFMT_X1R5G5B5 || in[3] >= 128 ? 0x8000 : 0) | Narrow(in[0], 5) << 10 | Narrow(in[1], 5) << 5 | Narrow(in[2], 5));
		break;
	case D3DFMT_A4R4G4B4:
		Write16(p, Narrow(in[3], 4) << 12 | Narrow(in[0], 4) << 8 | Narrow(in[1], 4) << 4 | Narrow(in[2], 4));
		break;
	case D3DFMT_A8:
		p[0] = in[3];
		break;
	default:
		break;
	}
}

// A loop that the compiler turns into one over several pixels at once
static void SwapRedAndBlue(const Byte *from, Byte *to, UINT count, unsigned int full)
{
	for (UINT i = 0; i < count; i++)
	{
		unsigned int pixel;
		memcpy(&pixel, from + i * 4, 4);
		pixel = (pixel & 0xFF00FF00) | (pixel >> 16 & 0xFF) | (pixel & 0xFF) << 16 | full;
		memcpy(to + i * 4, &pixel, 4);
	}
}

void DecodePicture(const void *source, D3DFORMAT format, int pitch, UINT width, UINT height, const PALETTEENTRY *palette, std::vector<Byte> &pixels)
{
	pixels.resize(width * height * 4);
	const Byte *from = (const Byte *)source;
	UINT unit = GetPixelSize(format);
	if (format == D3DFMT_A8R8G8B8 || format == D3DFMT_X8R8G8B8)		// most of them: only red and blue change places
	{
		const unsigned int full = format == D3DFMT_X8R8G8B8 ? 0xFF000000 : 0;
		for (UINT y = 0; y < height; y++)
			SwapRedAndBlue(from + (int)y * pitch, &pixels[y * width * 4], width, full);
		return;
	}
	if (IsCompressed(format))
	{
		for (UINT y = 0; y < height; y += 4)
		{
			for (UINT x = 0; x < width; x += 4)
			{
				Byte block[16][4];
				DecodeBlock(from + y / 4 * pitch + x / 4 * unit, format, block);
				for (int i = 0; i < 16; i++)
				{
					if (x + i % 4 < width && y + i / 4 < height)
						memcpy(&pixels[((y + i / 4) * width + x + i % 4) * 4], block[i], 4);
				}
			}
		}
		return;
	}
	for (UINT y = 0; y < height; y++)
	{
		for (UINT x = 0; x < width; x++)
			DecodePixel(from + (int)y * pitch + x * unit, format, palette, &pixels[(y * width + x) * 4]);
	}
}

static void EncodePicture(const std::vector<Byte> &pixels, UINT width, UINT height, void *destination, D3DFORMAT format, int pitch)
{
	Byte *to = (Byte *)destination;
	UINT unit = GetPixelSize(format);
	if (IsCompressed(format))
	{
		for (UINT y = 0; y < height; y += 4)
		{
			for (UINT x = 0; x < width; x += 4)
			{
				Byte block[16][4];
				for (int i = 0; i < 16; i++)
					memcpy(block[i], &pixels[(min(y + i / 4, height - 1) * width + min(x + i % 4, width - 1)) * 4], 4);
				EncodeBlock(block, format, to + y / 4 * pitch + x / 4 * unit);
			}
		}
		return;
	}
	if (format == D3DFMT_A8R8G8B8 || format == D3DFMT_X8R8G8B8)
	{
		for (UINT y = 0; y < height; y++)
			SwapRedAndBlue(&pixels[y * width * 4], to + (int)y * pitch, width, format == D3DFMT_X8R8G8B8 ? 0xFF000000 : 0);
		return;
	}
	for (UINT y = 0; y < height; y++)
	{
		for (UINT x = 0; x < width; x++)
			EncodePixel(&pixels[(y * width + x) * 4], format, to + y * pitch + x * unit);
	}
}

// Each new pixel is the average of the area that it covers
static std::vector<Byte> Scale(const std::vector<Byte> &pixels, UINT width, UINT height, UINT newWidth, UINT newHeight)
{
	std::vector<Byte> result(newWidth * newHeight * 4);
	for (UINT y = 0; y < newHeight; y++)
	{
		float top = (float)y * height / newHeight, bottom = (float)(y + 1) * height / newHeight;
		for (UINT x = 0; x < newWidth; x++)
		{
			float left = (float)x * width / newWidth, right = (float)(x + 1) * width / newWidth;
			float sum[4] = { 0, 0, 0, 0 }, total = 0;
			for (UINT v = (UINT)top; v < height && v < bottom; v++)
			{
				for (UINT u = (UINT)left; u < width && u < right; u++)
				{
					float area = (min(right, u + 1.0f) - max(left, (float)u)) * (min(bottom, v + 1.0f) - max(top, (float)v));
					total += area;
					for (int c = 0; c < 4; c++)
						sum[c] += area * pixels[(v * width + u) * 4 + c];
				}
			}
			for (int c = 0; c < 4; c++)
				result[(y * newWidth + x) * 4 + c] = total > 0 ? (Byte)(sum[c] / total + 0.5f) : 0;
		}
	}
	return result;
}

extern "C"
{
HRESULT D3DXLoadSurfaceFromMemory(IDirect3DSurface9 *surface, const PALETTEENTRY *, const RECT *destination, LPCVOID source, D3DFORMAT format, UINT pitch,
	const PALETTEENTRY *sourcePalette, const RECT *sourceRect, DWORD, D3DCOLOR)
{
	D3DSURFACE_DESC desc;
	D3DLOCKED_RECT locked;
	if (!source || !sourceRect || FAILED(surface->GetDesc(&desc)) || FAILED(surface->LockRect(&locked, destination, 0)))
		return D3DERR_INVALIDCALL;
	UINT width = sourceRect->right - sourceRect->left, height = sourceRect->bottom - sourceRect->top;
	UINT newWidth = destination ? destination->right - destination->left : desc.Width, newHeight = destination ? destination->bottom - destination->top : desc.Height;
	const Byte *from = (const Byte *)source;
	from += IsCompressed(format) ? sourceRect->top / 4 * pitch + sourceRect->left / 4 * GetPixelSize(format) : sourceRect->top * pitch + sourceRect->left * GetPixelSize(format);
	std::vector<Byte> pixels;
	DecodePicture(from, format, pitch, width, height, sourcePalette, pixels);
	if (width != newWidth || height != newHeight)
		pixels = Scale(pixels, width, height, newWidth, newHeight);
	EncodePicture(pixels, newWidth, newHeight, locked.pBits, desc.Format, locked.Pitch);
	return surface->UnlockRect();
}

HRESULT D3DXSaveSurfaceToFileA(LPCSTR name, D3DXIMAGE_FILEFORMAT, IDirect3DSurface9 *surface, const PALETTEENTRY *, const RECT *rect)
{
	D3DSURFACE_DESC desc;
	D3DLOCKED_RECT locked;
	if (FAILED(surface->GetDesc(&desc)) || FAILED(surface->LockRect(&locked, NULL, D3DLOCK_READONLY)))
		return D3DERR_INVALIDCALL;
	std::vector<Byte> pixels;
	DecodePicture(locked.pBits, desc.Format, locked.Pitch, desc.Width, desc.Height, NULL, pixels);
	surface->UnlockRect();
	int left = rect ? max((int)rect->left, 0) : 0, top = rect ? max((int)rect->top, 0) : 0;
	int right = rect ? min((int)rect->right, (int)desc.Width) : desc.Width, bottom = rect ? min((int)rect->bottom, (int)desc.Height) : desc.Height;
	int width = right - left, height = bottom - top, rowSize = (width * 3 + 3) & ~3;
	FILE *file = width > 0 && height > 0 ? fopen(FindPath(name).c_str(), "wb") : NULL;
	if (!file)
		return E_FAIL;
	Byte header[54] = { 'B', 'M' };
	auto write32 = [&](int at, unsigned int value) { Write16(header + at, value); Write16(header + at + 2, value >> 16); };
	write32(2, sizeof(header) + rowSize * height);
	write32(10, sizeof(header));
	write32(14, 40);
	write32(18, width);
	write32(22, height);
	write32(26, 1 | 24 << 16);
	write32(34, rowSize * height);
	fwrite(header, sizeof(header), 1, file);
	std::vector<Byte> row(rowSize);
	for (int y = bottom - 1; y >= top; y--)
	{
		for (int x = 0; x < width; x++)
		{
			const Byte *pixel = &pixels[(y * desc.Width + left + x) * 4];
			row[x * 3] = pixel[2];
			row[x * 3 + 1] = pixel[1];
			row[x * 3 + 2] = pixel[0];
		}
		fwrite(row.data(), rowSize, 1, file);
	}
	return fclose(file) ? E_FAIL : D3D_OK;
}
}
