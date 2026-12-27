// The PSP keeps the vertices of parts that get dents only once, in the vertex buffer and in the order of its chip: coordinates, color, normal, position
#ifndef PSPVERTICES_H
#define PSPVERTICES_H

#include <d3d9.h>

// Puts them into the buffer and returns where they are. They stay there. NULL: that does not work with this buffer
void *KeepVertices(IDirect3DVertexBuffer9 *buffer, DWORD format, UINT offset, const void *vertices, UINT size);
void KeptVerticesChanged(const void *vertices, UINT size);

#endif
