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
	return number >= most ? most : number <= -most ? -most : (int)(Rounded)(number);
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
// Lets a thread read what the draw needs, before the picture gets to it
struct AheadDraw
{
	IDirect3DVertexBuffer9 *m_vertices;
	IDirect3DIndexBuffer9 *m_indices;
	D3DPRIMITIVETYPE m_type;
	unsigned int m_firstVertex, m_leastVertex, m_numVertices, m_firstIndex, m_numPrimitives;
};
// turn: when it is drawn in the picture, see GetTurn
void PortReadAhead(const AheadDraw &draw, IDirect3DBaseTexture9 *texture, unsigned int turn);
// Quads that the game has written as the chip reads them best. The next draw takes them instead of the vertices in the buffer
struct QuadVertex
{
	unsigned int m_coordinates;		// 32768 is the whole picture, the second one in the upper half
	unsigned int m_color;			// as the chip wants it
	short m_position[4];			// 32768 is the reach
};
enum { MOST_QUADS = 1024 };
// Four vertices for each one, as a strip
void PortUseQuads(const QuadVertex *vertices, unsigned int count, const float *middle, float reach);
// The strips and lists of several draws as one strip in the buffer target, for port/game/CarBatches.cpp. The matrix leads from the part to where all of them are, 16
// numbers. All sources are the same buffer. Returns the number of vertices, 0 when it cannot be done
struct JoinedPart
{
	IDirect3DVertexBuffer9 *m_vertices;
	IDirect3DIndexBuffer9 *m_indices;
	D3DPRIMITIVETYPE m_type;
	unsigned int m_firstVertex, m_firstIndex, m_numIndices;
	const float *m_matrix;
};
// The same for things of the track that stand still, for port/game/StillObjects.cpp: in the place of the world, up to reach meters around middle, and with their light in
// the color of the vertices. The parts are from one buffer, too
enum { STILL_FORMAT = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1 };
struct StillLight { float m_colors[3][3]; };		// everywhere, from above, from the sun
bool CanJoinStill(IDirect3DVertexBuffer9 *source, DWORD format);
unsigned int JoinStill(IDirect3DVertexBuffer9 *target, const JoinedPart *parts, const StillLight *lights, int count, const float *middle, float reach, const float *sun);
bool CanJoinVertices(IDirect3DVertexBuffer9 *source);
unsigned int JoinVertices(IDirect3DVertexBuffer9 *target, DWORD format, const JoinedPart *parts, int count);
// For each direction the vertex that is farthest in it, when it is farther than most. False: the vertices are not in memory
bool FindOutermost(IDirect3DVertexBuffer9 *buffer, unsigned int first, unsigned int count, const float (*directions)[3], float (*points)[3], float *most, int numDirections);
void PortRaise(IDirect3DTexture9 *texture);		// what is drawn with this texture lies on the ground, but not exactly
void GetKeptCoordinates(IDirect3DVertexBuffer9 *buffer, const void *vertex, float *coordinates);

#endif
