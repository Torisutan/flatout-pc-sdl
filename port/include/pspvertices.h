// The PSP keeps the vertices of parts that get dents only once, in the vertex buffer and as its chip reads them
#ifndef PSPVERTICES_H
#define PSPVERTICES_H

#include <d3d9.h>
#include <math.h>

enum { KEPT_SCALE = 8 };	// meters from the middle of the model to the largest number of a position
// 20 bytes for a vertex with a color, 14 without
struct KeptVertex
{
	unsigned short m_u, m_v;
	unsigned int m_color;
	signed char m_normal[4];
	short m_position[4];
};
struct KeptPlainVertex
{
	unsigned short m_u, m_v;
	signed char m_normal[4];
	short m_position[3];
};
inline int GetKeptSize(DWORD format) { return format & D3DFVF_DIFFUSE ? sizeof(KeptVertex) : sizeof(KeptPlainVertex); }
inline int ToKept(float value, float scale, int most)
{
	float number = value * scale;
	return number >= most ? most : number <= -most ? -most : (int)lrintf(number);
}
inline void PutKeptVertex(void *vertices, int index, DWORD format, const float *position, const float *normal, unsigned int color)
{
	char *vertex = (char *)vertices + index * GetKeptSize(format);
	bool hasColor = (format & D3DFVF_DIFFUSE) != 0;
	signed char *normals = hasColor ? ((KeptVertex *)vertex)->m_normal : ((KeptPlainVertex *)vertex)->m_normal;
	short *place = hasColor ? ((KeptVertex *)vertex)->m_position : ((KeptPlainVertex *)vertex)->m_position;
	for (int i = 0; i < 3; i++)
	{
		normals[i] = (signed char)ToKept(normal[i], 127.0f, 127);
		place[i] = (short)ToKept(position[i], 32768.0f / KEPT_SCALE, 32767);
	}
	if (hasColor)
		((KeptVertex *)vertex)->m_color = color;
}

// Puts them into the buffer and returns where they are. They stay there. NULL: that does not work with this buffer
void *KeepVertices(IDirect3DVertexBuffer9 *buffer, DWORD format, UINT offset, const void *vertices, UINT size);
void KeptVerticesChanged(const void *vertices, UINT size);
void GetKeptCoordinates(IDirect3DVertexBuffer9 *buffer, const void *vertex, float *coordinates);

// A level of a compressed picture that the chip gets smaller, straight out of the file and a few rows at a time: as a whole it takes up to 512 KB in one
// piece, which there may not be after the first race. False: nothing is read, the game has to fill the level. In port/psp/Renderer.cpp
struct IDirect3DTexture9;
typedef void (*ReadBytes)(void *file, void *to, int size);
bool PortReadPicture(IDirect3DTexture9 *texture, unsigned int level, ReadBytes read, void *file);

#endif
