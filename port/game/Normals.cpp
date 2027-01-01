// Normals for the track, see normals.h
#include <algorithm>
#include <math.h>
#include <string.h>
#include <vector>
#include "DeviceBuffers.h"
#include "LineBatch.h"
#include "Model.h"
#include "RenderDevice.h"
#include "TrackNodes.h"
#include "TrackObject.h"
#include "Tree.h"
#include "VectorTools.h"
#include "normals.h"
#include "options.h"

namespace
{

const float SMOOTH = 0.7f;		// cosine: triangles that differ by less than about 45 degrees are one round surface
const float SAME_PLACE = 512.0f;	// places closer than about 2 mm are the same

// A vertex of a triangle
struct Corner
{
	int m_place[3];
	int m_vertex;		// in all buffers
	Vector3 m_normal;	// of the triangle, as long as the angle here
	bool IsAt(const Corner &other) const { return !memcmp(m_place, other.m_place, sizeof(m_place)); }
};
// By place and then by vertex, in two comparisons at most
struct CornerKey
{
	unsigned long long m_first, m_second;
	unsigned int m_corner;
	bool operator<(const CornerKey &other) const { return m_first != other.m_first ? m_first < other.m_first : m_second < other.m_second; }
};
unsigned long long Join(int high, int low) { return (unsigned long long)((unsigned int)high ^ 0x80000000u) << 32 | ((unsigned int)low ^ 0x80000000u); }

int RoundDown(float number)
{
	const int whole = (int)number;
	return whole - (number < (float)whole);
}
// As acosf, wrong by less than 0.0000005: the function of the C library takes ten times as long on Windows
float GetAngle(float cosine)
{
	const float x = fabsf(cosine);
	const float angle = sqrtf(1.0f - x) * (1.5707963050f + x * (-0.2145988016f + x * (0.0889789874f + x * (-0.0501743046f + x * (0.0308918810f + x * (-0.0170881256f + x * (0.0066700901f - 0.0012624911f * x)))))));
	return cosine < 0.0f ? 3.14159265f - angle : angle;
}

float Dot(const Vector3 &a, const Vector3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vector3 Make(float x, float y, float z)
{
	Vector3 made;
	made.x = x;
	made.y = y;
	made.z = z;
	return made;
}
float GetLength(const Vector3 &a) { return sqrtf(Dot(a, a)); }
void AddTo(Vector3 &sum, const Vector3 &a)
{
	sum.x += a.x;
	sum.y += a.y;
	sum.z += a.z;
}

void AddTriangle(std::vector<Corner> &corners, const char *vertices, int size, int first, const int *indices)
{
	Vector3 at[3];
	int i;
	for (i = 0; i < 3; i++)
		memcpy(&at[i], vertices + indices[i] * size, sizeof(Vector3));
	Vector3 a, b, normal;
	a.SetDifference(at[1], at[0]);
	b.SetDifference(at[2], at[0]);
	normal.x = a.y * b.z - a.z * b.y;
	normal.y = a.z * b.x - a.x * b.z;
	normal.z = a.x * b.y - a.y * b.x;
	float length = GetLength(normal);
	if (!(length > 1.0e-8f))
		return;
	for (i = 0; i < 3; i++)
	{
		a.SetDifference(at[(i + 1) % 3], at[i]);
		b.SetDifference(at[(i + 2) % 3], at[i]);
		float cosine = Dot(a, b) / (GetLength(a) * GetLength(b));
		float angle = GetAngle(std::max(-1.0f, std::min(1.0f, cosine)));
		Corner corner;
		const float *place = &at[i].x;
		for (int j = 0; j < 3; j++)
			corner.m_place[j] = RoundDown(place[j] * SAME_PLACE + 0.5f);
		corner.m_vertex = first + indices[i];
		corner.m_normal = Make(normal.x / length * angle, normal.y / length * angle, normal.z / length * angle);
		corners.push_back(corner);
	}
}

// from, to: the corners at one place. A vertex gets the triangles there that go on smoothly from its own ones. When its own ones make an edge it gets none,
// then the other vertices of a triangle decide
void SmoothPlace(const std::vector<Corner> &corners, size_t from, size_t to, std::vector<Vector3> &normals)
{
	size_t next;
	for (size_t i = from; i < to; i = next)
	{
		Vector3 own = corners[i].m_normal;
		for (next = i + 1; next < to && corners[next].m_vertex == corners[i].m_vertex; next++)
			AddTo(own, corners[next].m_normal);
		float length = GetLength(own);
		if (length < 1.0e-6f)
			continue;
		size_t j;
		for (j = i; j < next; j++)
		{
			if (Dot(own, corners[j].m_normal) < SMOOTH * length * GetLength(corners[j].m_normal))
				break;
		}
		if (j < next)
			continue;
		Vector3 sum = Make(0.0f, 0.0f, 0.0f);
		for (j = from; j < to; j++)
		{
			if (Dot(own, corners[j].m_normal) >= SMOOTH * length * GetLength(corners[j].m_normal))
				AddTo(sum, corners[j].m_normal);
		}
		length = GetLength(sum);
		if (length > 1.0e-6f)
			normals[corners[i].m_vertex] = Make(sum.x / length, sum.y / length, sum.z / length);
	}
}

void Smooth(std::vector<Corner> &corners, std::vector<Vector3> &normals)
{
	{
		std::vector<CornerKey> keys(corners.size());
		for (size_t i = 0; i < keys.size(); i++)
		{
			keys[i].m_first = Join(corners[i].m_place[0], corners[i].m_place[1]);
			keys[i].m_second = Join(corners[i].m_place[2], corners[i].m_vertex);
			keys[i].m_corner = (unsigned int)i;
		}
		std::sort(keys.begin(), keys.end());
		std::vector<Corner> sorted(corners.size());
		for (size_t i = 0; i < keys.size(); i++)
			sorted[i] = corners[keys[i].m_corner];
		corners.swap(sorted);
	}
	size_t from, to;
	for (from = 0; from < corners.size(); from = to)
	{
		for (to = from + 1; to < corners.size() && corners[to].IsAt(corners[from]); to++)
			;
		SmoothPlace(corners, from, to, normals);
	}
}

// All triangles of a part
void Visit(const DrawCall &call, const ModelBuffer *buffers, int numBuffers, const std::vector<char *> &memory, const std::vector<int> &first, TrackVisitor &visitor)
{
	int vertices = 0, indices = 0;
	while (vertices < numBuffers && (buffers[vertices].m_type != BUFFER_VERTICES || buffers[vertices].m_vertices != call.m_vertexBuffer))
		vertices++;
	while (indices < numBuffers && (buffers[indices].m_type != BUFFER_INDICES || buffers[indices].m_indices != call.m_indexBuffer))
		indices++;
	bool strip = call.m_primitiveType == D3DPT_TRIANGLESTRIP;
	if (vertices == numBuffers || !memory[vertices] || (!strip && call.m_primitiveType != D3DPT_TRIANGLELIST))
		return;
	const unsigned short *numbers = indices < numBuffers && call.m_numIndices ? (const unsigned short *)memory[indices] + call.m_firstIndex : NULL;
	int numNumbers = numbers ? buffers[indices].m_count - call.m_firstIndex : buffers[vertices].m_count;
	for (int j = 0; j < call.m_numPrimitives; j++)
	{
		int start = strip ? j : 3 * j, triangle[3];
		if (start + 3 > numNumbers)
			break;
		bool isInside = true;
		for (int k = 0; k < 3; k++)
		{
			int index = start + (strip && (j & 1) && k ? 3 - k : k);
			triangle[k] = call.m_firstVertex + (numbers ? numbers[index] : index);
			isInside &= triangle[k] < buffers[vertices].m_count;
		}
		if (isInside)
			visitor.Visit(call, memory[vertices], buffers[vertices].m_elementSize, first[vertices], triangle);
	}
}
void Visit(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers, const std::vector<char *> &memory, const std::vector<int> &first, TrackVisitor &visitor)
{
	// Only what stands where its vertices say: the shaders do not know the matrix of an object
	for (int i = 0; i < objects->m_numTrackParts; i++)
		Visit(*objects->m_trackParts[i].m_call, buffers, numBuffers, memory, first, visitor);
}

}

static void LockAndVisit(TrackObjects *objects, const TrackObjects *trees, const Model *model, const ModelBuffer *buffers, int numBuffers, TrackVisitor &visitor)
{
	int i, numVertices = 0;
	std::vector<int> first(numBuffers);
	std::vector<char *> memory(numBuffers);
	for (i = 0; i < numBuffers; i++)
	{
		first[i] = numVertices;
		if (buffers[i].m_type == BUFFER_VERTICES)
		{
			numVertices += buffers[i].m_count;
			memory[i] = (char *)buffers[i].m_vertices->Lock(0, 0, D3DLOCK_READONLY);
		}
		else if (buffers[i].m_type == BUFFER_INDICES)
			memory[i] = (char *)buffers[i].m_indices->Lock(0, 0, D3DLOCK_READONLY);
	}
	if (objects)
		Visit(objects, buffers, numBuffers, memory, first, visitor);
	for (i = 0; trees && i < trees->m_numTrees; i++)
	{
		const Tree &tree = trees->m_trees[i];
		if (tree.m_trunk)
			Visit(*tree.m_trunk, buffers, numBuffers, memory, first, visitor);
		if (tree.m_branches)
			Visit(*tree.m_branches, buffers, numBuffers, memory, first, visitor);
	}
	for (DrawCall *const *part = model ? model->m_parts.m_begin : NULL; model && part != model->m_parts.m_end; part++)
		Visit(**part, buffers, numBuffers, memory, first, visitor);
	for (i = 0; i < numBuffers; i++)
	{
		if (memory[i] && buffers[i].m_type == BUFFER_VERTICES)
			buffers[i].m_vertices->Unlock();
		else if (memory[i])
			buffers[i].m_indices->Unlock();
	}
}
void PortVisitTrack(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers, TrackVisitor &visitor) { LockAndVisit(objects, NULL, NULL, buffers, numBuffers, visitor); }
void PortVisitTrees(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers, TrackVisitor &visitor) { LockAndVisit(NULL, objects, NULL, buffers, numBuffers, visitor); }
void PortVisitModel(const Model &model, const ModelBuffer *buffers, int numBuffers, TrackVisitor &visitor) { LockAndVisit(NULL, NULL, &model, buffers, numBuffers, visitor); }

void PortMakeNormals(const void *vertices, int size, int numVertices, const unsigned int *indices, size_t numIndices, std::vector<Vector3> &normals)
{
	std::vector<Corner> corners;
	corners.reserve(numIndices);
	for (size_t i = 0; i + 3 <= numIndices; i += 3)
		AddTriangle(corners, (const char *)vertices, size, 0, (const int *)indices + i);
	normals.assign(numVertices, Make(0.0f, 0.0f, 0.0f));
	Smooth(corners, normals);
}

void PortAddNormals(TrackObjects *objects, ModelBuffer *buffers, int numBuffers)
{
	if (GetPortOption(OPTION_RELIEF) <= 0.0f && GetPortOption(OPTION_MATERIALS) <= 0.0f)
		return;
	int i, numVertices = 0;
	std::vector<int> first(numBuffers);
	std::vector<char *> memory(numBuffers);
	for (i = 0; i < numBuffers; i++)
	{
		first[i] = numVertices;
		if (buffers[i].m_type == BUFFER_VERTICES && !(buffers[i].m_format & D3DFVF_NORMAL))		// loose things have their own
		{
			numVertices += buffers[i].m_count;
			memory[i] = (char *)buffers[i].m_vertices->Lock(0, 0, D3DLOCK_READONLY);
		}
		else if (buffers[i].m_type == BUFFER_INDICES)
			memory[i] = (char *)buffers[i].m_indices->Lock(0, 0, D3DLOCK_READONLY);
	}

	std::vector<Corner> corners;
	struct : TrackVisitor
	{
		std::vector<Corner> *m_corners;
		void Visit(const DrawCall &, const char *vertices, int size, int first, const int *indices) { AddTriangle(*m_corners, vertices, size, first, indices); }
	} visitor;
	visitor.m_corners = &corners;
	Visit(objects, buffers, numBuffers, memory, first, visitor);
	std::vector<Vector3> normals(numVertices, Make(0.0f, 0.0f, 0.0f));
	Smooth(corners, normals);

	for (i = 0; i < numBuffers; i++)
	{
		ModelBuffer &buffer = buffers[i];
		if (!memory[i])
			continue;
		if (buffer.m_type == BUFFER_INDICES)
		{
			buffer.m_indices->Unlock();
			continue;
		}
		int size = buffer.m_elementSize, newSize = size + sizeof(Vector3);
		VertexBuffer *vertices = g_renderDevice->CreateVertexBuffer(buffer.m_format, newSize, buffer.m_count, D3DUSAGE_WRITEONLY, D3DPOOL_MANAGED);
		char *target = vertices ? (char *)vertices->Lock(0, 0, 0) : NULL;
		if (!target)
		{
			if (vertices)
				vertices->Release();
			buffer.m_vertices->Unlock();
			continue;
		}
		for (int j = 0; j < buffer.m_count; j++)
		{
			memcpy(target + j * newSize, memory[i] + j * size, size);
			memcpy(target + j * newSize + size, &normals[first[i] + j], sizeof(Vector3));
		}
		vertices->Unlock();
		vertices->GetBuffer()->SetNormals(size);
		buffer.m_vertices->Unlock();
		for (int k = 0; k < objects->m_numParts; k++)
		{
			DrawCall &call = objects->m_parts[k];
			if (call.m_vertexBuffer == buffer.m_vertices)
			{
				call.m_vertexBuffer = vertices;
				call.m_vertexSize = newSize;
			}
		}
		buffer.m_vertices->Release();
		buffer.m_vertices = vertices;
		buffer.m_elementSize = newSize;
	}
}
