#ifndef NORMALS_H
#define NORMALS_H

// The track has no normals. For the shine and the bumps (OPTION_MATERIALS, OPTION_RELIEF) they are calculated when it is loaded: smooth over what is round, not over
// edges. They come behind the other values of a vertex (IDirect3DVertexBuffer9::SetNormals), so what the game reads and draws stays as it is.
class Model;
class TrackObjects;
struct ModelBuffer;
struct DrawCall;

// Gets each triangle of the ground and the buildings
struct TrackVisitor
{
	virtual void Visit(const DrawCall &call, const char *vertices, int size, int first, const int *indices) = 0;
};
void PortVisitTrack(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers, TrackVisitor &visitor);
void PortVisitTrees(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers, TrackVisitor &visitor);	// trunks and branches
void PortVisitModel(const Model &model, const ModelBuffer *buffers, int numBuffers, TrackVisitor &visitor);	// in its own space

void PortAddNormals(TrackObjects *objects, ModelBuffer *buffers, int numBuffers);

#endif
