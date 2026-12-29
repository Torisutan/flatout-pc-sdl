// Models with fewer triangles for the PSP, with meshoptimizer. It only leaves vertices out, so the colors, which the files of the weather number, stay right.
#ifndef __PSP__
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <vector>
#include <windows.h>
#include <d3d9.h>
#include "../../third_party/meshoptimizer/meshoptimizer.h"
#include "pspdata.h"

bool SimplifyMesh(const char *vertices, int numVertices, int vertexSize, unsigned int format, const unsigned short *indices, int numIndices, bool isStrip, const unsigned char *locks, const unsigned int *colors, int numColors, float error, float normalWeight, bool prunes, SimpleMesh &mesh)
{
	if ((format & D3DFVF_POSITION_MASK) != D3DFVF_XYZ || numVertices < 3 || numIndices < 3)
		return false;
	std::vector<unsigned int> list;
	for (int i = 0; i + 2 < numIndices; i += isStrip ? 1 : 3)
	{
		unsigned int a = indices[i], b = indices[i + 1], c = indices[i + 2];
		if (a >= (unsigned int)numVertices || b >= (unsigned int)numVertices || c >= (unsigned int)numVertices)
			return false;
		if (a == b || b == c || a == c)
			continue;
		if (isStrip && (i & 1))
			std::swap(a, b);
		list.insert(list.end(), { a, b, c });
	}
	if (list.empty())
		return false;

	// Normal and the coordinates of the textures, which are also a measure in meters: a texture usually goes over a few of them
	int normal = -1, place = 12, numCoordinates = (format & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
	if (format & D3DFVF_NORMAL)
	{
		normal = place;
		place += 12;
	}
	if (format & D3DFVF_DIFFUSE)
		place += 4;
	if (format & D3DFVF_SPECULAR)
		place += 4;
	numCoordinates = std::min(numCoordinates, std::max(0, (vertexSize - place) / 8));
	int numOthers = 3 + 2 * std::min(numCoordinates, 2), numAttributes = numOthers + 3 * numColors;
	std::vector<int> apart;
	std::vector<float> positions(numVertices * 3), attributes(numVertices * numAttributes);
	for (int i = 0; i < numVertices; i++)
	{
		const char *vertex = vertices + i * vertexSize;
		memcpy(&positions[i * 3], vertex, 12);
		float *to = &attributes[i * numAttributes];
		if (normal >= 0)
			memcpy(to, vertex + normal, 12);
		if (numOthers > 3)
			memcpy(to + 3, vertex + place, (numOthers - 3) * 4);
		for (int k = 0; k < numColors * 3; k++)
			to[numOthers + k] = (colors[i * numColors + k / 3] >> k % 3 * 8 & 0xFF) / 255.0f;
	}
	// Two sides of a sheet on the same points, such as a hood and its underside, are two surfaces: else each point of them would be such an edge
	std::map<std::array<float, 3>, int> sides;
	for (int i = 0; i < numVertices && normal >= 0; i++)
	{
		const int first = sides.insert({ { positions[i * 3], positions[i * 3 + 1], positions[i * 3 + 2] }, i }).first->second;
		const float *a = &attributes[first * numAttributes], *b = &attributes[i * numAttributes];
		if (a[0] * b[0] + a[1] * b[1] + a[2] * b[2] < -0.3f)
			apart.push_back(i);
	}
	for (size_t i = 0; i < apart.size(); i++)
		positions[apart[i] * 3 + 1] += 0.0005f;
	// An edge where the texture jumps stays close up, one where only the light does may go
	std::vector<unsigned char> flags(numVertices);
	std::map<std::array<float, 3>, int> firsts;
	for (int pass = 0; pass < 2; pass++)
		for (int i = 0; i < numVertices; i++)
		{
			int first = firsts.insert({ { positions[i * 3], positions[i * 3 + 1], positions[i * 3 + 2] }, i }).first->second;
			for (int k = 3; k < numOthers && !prunes; k++)
				if (fabsf(attributes[i * numAttributes + k] - attributes[first * numAttributes + k]) > 0.02f)
					flags[first] = meshopt_SimplifyVertex_Protect;
			flags[i] = flags[first];
		}
	for (int i = 0; i < numVertices; i++)
		if (locks && locks[i])
			flags[i] |= meshopt_SimplifyVertex_Lock;
	std::vector<float> weights(numAttributes, prunes ? 0.1f : 0.5f);		// at a distance the skin may slip a little
	std::fill(weights.begin(), weights.begin() + 3, normalWeight);
	std::fill(weights.begin() + numOthers, weights.end(), 1.0f / sqrtf((float)std::max(numColors, 1)));
	std::vector<unsigned int> simple(list.size());
	size_t count = 0;
	for (int i = 0; i < 4 && count < 3; i++, error *= 0.25f)	// something small can disappear as a whole
		count = meshopt_simplifyWithAttributes(simple.data(), list.data(), list.size(), positions.data(), numVertices, 12, attributes.data(), numAttributes * 4, weights.data(), numAttributes, flags.data(), 0, error,
			meshopt_SimplifyPermissive | meshopt_SimplifyErrorAbsolute | (prunes ? meshopt_SimplifyPrune : 0), NULL);
	if (count < 3)
		return false;
	simple.resize(count);

	// The chip reads each vertex of a list anew, so a strip is better when it is shorter
	meshopt_optimizeVertexCacheStrip(simple.data(), simple.data(), count, numVertices);
	std::vector<unsigned int> strip(meshopt_stripifyBound(count));
	strip.resize(meshopt_stripify(strip.data(), simple.data(), count, numVertices, 0));
	mesh.m_isStrip = strip.size() < count;
	const std::vector<unsigned int> &best = mesh.m_isStrip ? strip : simple;
	if (best.size() >= (size_t)numIndices || best.size() > 65535)
		return false;
	std::vector<int> number(numVertices, -1), used;
	mesh.m_indices = new unsigned short[best.size()];
	for (size_t i = 0; i < best.size(); i++)
	{
		int &to = number[best[i]];
		if (to < 0)
		{
			to = (int)used.size();
			used.push_back(best[i]);
		}
		mesh.m_indices[i] = (unsigned short)to;
	}
	mesh.m_numIndices = (int)best.size();
	mesh.m_numVertices = (int)used.size();
	mesh.m_vertices = new int[used.size()];
	std::copy(used.begin(), used.end(), mesh.m_vertices);
	return true;
}

void FreeMesh(SimpleMesh &mesh)
{
	delete[] mesh.m_vertices;
	delete[] mesh.m_indices;
	mesh = SimpleMesh();
}
#endif
