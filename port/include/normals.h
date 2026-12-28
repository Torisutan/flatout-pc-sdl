#ifndef NORMALS_H
#define NORMALS_H

#include <vector>

// The track has no normals. For the shine and the bumps (OPTION_MATERIALS, OPTION_RELIEF) they are calculated when it is loaded: smooth over what is round, not over
// edges. They come behind the other values of a vertex (IDirect3DVertexBuffer9::SetNormals), so what the game reads and draws stays as it is.
class Model;
class TrackObjects;
struct ModelBuffer;
struct DrawCall;
class Vector3;

// Gets each triangle of the ground and the buildings
struct TrackVisitor
{
	virtual void Visit(const DrawCall &call, const char *vertices, int size, int first, const int *indices) = 0;
};
void PortVisitTrack(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers, TrackVisitor &visitor);
void PortVisitTrees(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers, TrackVisitor &visitor);	// trunks and branches
void PortVisitModel(const Model &model, const ModelBuffer *buffers, int numBuffers, TrackVisitor &visitor);	// in its own space

// The same for triangles anywhere: one for each vertex, 0 where it has none, as at an edge
void PortMakeNormals(const void *vertices, int size, int numVertices, const unsigned int *indices, size_t numIndices, std::vector<Vector3> &normals);
void PortAddNormals(TrackObjects *objects, ModelBuffer *buffers, int numBuffers);

#endif
