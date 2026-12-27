// port/game/PspData.cpp makes smaller data for the PSP, port/src/Simplify.cpp the models
#ifndef PSPDATA_H
#define PSPDATA_H

struct SimpleMesh
{
	int m_numVertices, m_numIndices;
	bool m_isStrip;
	int *m_vertices;			// numbers in the old ones
	unsigned short *m_indices;
};
// error: how far the new surface may be from the old one, in meters. prunes: for a distance, loose pieces smaller than that go, and edges where the texture jumps. Returns false when nothing is gained. The memory belongs to the port, not to the game
bool SimplifyMesh(const char *vertices, int numVertices, int vertexSize, unsigned int format, const unsigned short *indices, int numIndices, bool isStrip, const unsigned char *locks, const unsigned int *colors, int numColors, float error, float normalWeight, bool prunes, SimpleMesh &mesh);
void FreeMesh(SimpleMesh &mesh);

bool MakePspData(const char *name);		// from the archives that are open
const char *GetPspDataName();			// NULL when it is not wanted

#endif
