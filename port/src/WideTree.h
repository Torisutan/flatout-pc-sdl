// Follows rays through a tree with eight boxes in each node, and eight triangles in each leaf. Made twice from WideTree.inl: for every processor, and for those with AVX2
#ifndef WIDETREE_H
#define WIDETREE_H
#include <cstdint>

struct alignas(32) WideNode
{
	float m_low[3][8], m_high[3][8];	// of those that are not there the low sides are above the high ones
	int m_next[8];						// a node, or ~ a leaf
};
struct alignas(32) WideLeaf
{
	float m_start[3][8], m_a[3][8], m_b[3][8];		// a corner, and from it to the others. 0: no triangle
	float m_density[8];					// of 1024
	uint32_t m_chance[8];				// another one for each triangle
	int m_first;						// the number of the first triangle, the others follow
	bool m_hasHoles;
};
struct WideRay
{
	float m_from[3], m_to[3];
	float m_distance;					// no further. Afterwards: where it hit
	uint32_t m_number;
	bool m_any;							// whether there is something is enough
};
// The number of the triangle, or -1
typedef int (*TraceFunction)(const WideNode *nodes, const WideLeaf *leaves, WideRay &ray);
int TraceWide(const WideNode *nodes, const WideLeaf *leaves, WideRay &ray);
int TraceWideAvx2(const WideNode *nodes, const WideLeaf *leaves, WideRay &ray);
#endif
