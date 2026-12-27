#ifndef NORMALS_H
#define NORMALS_H

// The track has no normals. For the shine and the bumps (OPTION_MATERIALS, OPTION_RELIEF) they are calculated when it is loaded: smooth over what is round, not over
// edges. They come behind the other values of a vertex (IDirect3DVertexBuffer9::SetNormals), so what the game reads and draws stays as it is.
class TrackObjects;
struct ModelBuffer;

void PortAddNormals(TrackObjects *objects, ModelBuffer *buffers, int numBuffers);

#endif
