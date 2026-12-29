// Makes the data for the PSP out of the files of the original: simpler models, in an archive next to the others (flatout --psp-data FILE). The game itself is the same, it
// finds these files first. What the simulation reads, such as geometry/track_cdb.gen, is never changed.
#ifndef __PSP__
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "Bfs.h"
#include "File.h"
#include "Model.h"
#include "pspdata.h"
#include "psppicture.h"

typedef std::vector<char> Bytes;

// Reads a file from its start to its end and keeps the parts that stay as they are
struct ByteReader
{
	explicit ByteReader(const Bytes &data) : m_data(data), m_place(0), m_isBroken(false) {}
	const char *Take(size_t size)
	{
		if (m_isBroken || size > m_data.size() - m_place)
		{
			m_isBroken = true;
			return NULL;
		}
		const char *result = m_data.empty() ? NULL : &m_data[0] + m_place;
		m_place += size;
		return result;
	}
	int ReadInt()
	{
		int value = 0;
		if (const char *from = Take(4))
			memcpy(&value, from, 4);
		return value;
	}
	void SkipString()
	{
		const char *c;
		while ((c = Take(1)) && *c)
			;
	}
	std::string ReadName()
	{
		size_t start = m_place;
		SkipString();
		return m_isBroken ? std::string() : std::string(&m_data[start]);
	}
	const Bytes &m_data;
	size_t m_place;
	bool m_isBroken;
};

static void Append(Bytes &out, const void *data, size_t size) { out.insert(out.end(), (const char *)data, (const char *)data + size); }
static void AppendInt(Bytes &out, int value) { Append(out, &value, 4); }

struct RawBuffer
{
	int m_type;
	int m_header[4];		// without the type
	int m_headerSize;
	int m_elementSize;
	const char *m_data;
	size_t m_size;
	Bytes m_new;
};
struct RawPart
{
	int m_header[7];
	char m_bounds[24];
	std::vector<std::pair<int, int> > m_used;	// buffer and place in it
};
// A curve that goes through all places of a square, so that what is close on it is close there, too
static unsigned int GetPlaceOnCurve(const RawPart &part)
{
	float bounds[3];
	memcpy(bounds, part.m_bounds, sizeof(bounds));
	unsigned int place = 0;
	for (int axis = 0; axis < 2; axis++)
	{
		const unsigned int number = (unsigned int)min(max((bounds[axis * 2] + 8192.0f) * 4.0f, 0.0f), 65535.0f);
		for (int bit = 0; bit < 16; bit++)
			place |= (number >> bit & 1) << (bit * 2 + axis);
	}
	return place;
}
// For a car: its models and nodes, which stand behind the parts. LodSet chooses between up to three models of a node by their distance, and no car of the original has more than one
struct RawModel
{
	int m_unk[2];
	std::string m_name;
	char m_box[28];
	std::vector<int> m_parts;
};
struct RawNode
{
	int m_unk[3];
	std::string m_name, m_parent;
	char m_matrix[64];
	std::vector<int> m_lods;
};
struct CarModels
{
	std::vector<RawModel> m_models;
	std::vector<RawNode> m_nodes;
	bool Read(ByteReader &in)
	{
		m_models.resize(max(0, min(in.ReadInt(), 65536)));
		for (size_t i = 0; i < m_models.size() && !in.m_isBroken; i++)
		{
			RawModel &model = m_models[i];
			model.m_unk[0] = in.ReadInt();
			model.m_unk[1] = in.ReadInt();
			model.m_name = in.ReadName();
			if (const char *box = in.Take(28))
				memcpy(model.m_box, box, 28);
			for (int k = in.ReadInt(); k > 0 && !in.m_isBroken; k--)
				model.m_parts.push_back(in.ReadInt());
		}
		m_nodes.resize(in.m_isBroken ? 0 : max(0, min(in.ReadInt(), 65536)));
		for (size_t i = 0; i < m_nodes.size() && !in.m_isBroken; i++)
		{
			RawNode &node = m_nodes[i];
			node.m_unk[0] = in.ReadInt();
			node.m_name = in.ReadName();
			node.m_parent = in.ReadName();
			node.m_unk[1] = in.ReadInt();
			node.m_unk[2] = in.ReadInt();
			if (const char *matrix = in.Take(64))
				memcpy(node.m_matrix, matrix, 64);
			for (int k = in.ReadInt(); k > 0 && !in.m_isBroken; k--)
			{
				node.m_lods.push_back(in.ReadInt());
				if (node.m_lods.back() < 0 || (size_t)node.m_lods.back() >= m_models.size())
					return false;
			}
		}
		return !in.m_isBroken;
	}
	void Write(Bytes &out) const
	{
		AppendInt(out, (int)m_models.size());
		for (size_t i = 0; i < m_models.size(); i++)
		{
			const RawModel &model = m_models[i];
			Append(out, model.m_unk, 8);
			Append(out, model.m_name.c_str(), model.m_name.size() + 1);
			Append(out, model.m_box, 28);
			AppendInt(out, (int)model.m_parts.size());
			for (size_t k = 0; k < model.m_parts.size(); k++)
				AppendInt(out, model.m_parts[k]);
		}
		AppendInt(out, (int)m_nodes.size());
		for (size_t i = 0; i < m_nodes.size(); i++)
		{
			const RawNode &node = m_nodes[i];
			AppendInt(out, node.m_unk[0]);
			Append(out, node.m_name.c_str(), node.m_name.size() + 1);
			Append(out, node.m_parent.c_str(), node.m_parent.size() + 1);
			Append(out, node.m_unk + 1, 8);
			Append(out, node.m_matrix, 64);
			AppendInt(out, (int)node.m_lods.size());
			for (size_t k = 0; k < node.m_lods.size(); k++)
				AppendInt(out, node.m_lods[k]);
		}
	}
	// The other nodes are small and get an end of their own in CarModel.cpp, which needs one of the three places, or belong to the view from inside
	static bool HasDistances(const std::string &name)
	{
		static const char *const names[] = { "body", "part_", "door_", "hood", "trunk", "exhaust", "tire_", "male", "female" };		// the last two: drivers
		if (name.find("_shadow") != std::string::npos || name.find("_crash") != std::string::npos)
			return false;
		for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
			if (!name.compare(0, strlen(names[i]), names[i]))
				return true;
		return false;
	}
};
struct Totals { unsigned int m_before, m_after, m_kept, m_bytesBefore, m_bytesAfter; };

// The same up to the parts in the files of tracks and of models. car: only the triangles change, as crash.dat has a place for each vertex. It gets models for a distance, which are more triangles of the same vertices, so that they show each dent. Returns false when there is something unknown in it, the file stays as it is then
static bool SimplifyParts(ByteReader &in, Bytes &out, const std::set<int> &keptMaterials, const std::vector<Bytes> &weathers, CarModels *car, float error, float normalWeight, Totals &totals)
{
	std::vector<RawBuffer> buffers(max(0, min(in.ReadInt(), 65536)));
	for (size_t i = 0; i < buffers.size() && !in.m_isBroken; i++)
	{
		RawBuffer &buffer = buffers[i];
		buffer.m_type = in.ReadInt();
		buffer.m_headerSize = buffer.m_type == BUFFER_VERTICES ? 4 : buffer.m_type == BUFFER_INDICES ? 2 : buffer.m_type == BUFFER_MEMORY ? 3 : 0;
		if (!buffer.m_headerSize)
			return false;
		for (int k = 0; k < buffer.m_headerSize; k++)
			buffer.m_header[k] = in.ReadInt();
		buffer.m_elementSize = buffer.m_type == BUFFER_INDICES ? 2 : buffer.m_header[2];
		if (buffer.m_header[1] < 0 || buffer.m_elementSize <= 0)
			return false;
		buffer.m_size = (size_t)buffer.m_header[1] * buffer.m_elementSize;
		buffer.m_data = in.Take(buffer.m_size);
	}
	std::vector<RawPart> parts(in.m_isBroken ? 0 : max(0, min(in.ReadInt(), 1 << 20)));
	for (size_t i = 0; i < parts.size() && !in.m_isBroken; i++)
	{
		for (int k = 0; k < 7; k++)
			parts[i].m_header[k] = in.ReadInt();
		if (const char *bounds = in.Take(24))
			memcpy(parts[i].m_bounds, bounds, 24);
		int numUsed = in.ReadInt();
		if (numUsed < 0 || numUsed > 8)
			return false;
		for (int k = 0; k < numUsed; k++)
		{
			int buffer = in.ReadInt();
			int place = in.ReadInt();
			if (buffer < 0 || (size_t)buffer >= buffers.size() || place < 0)
				return false;
			parts[i].m_used.push_back(std::make_pair(buffer, place));
		}
	}
	if (in.m_isBroken)
		return false;

	const bool keepsVertices = car != NULL;
	std::vector<bool> hasDistances(parts.size());
	if (car)
	{
		if (!car->Read(in))
			return false;
		for (size_t i = 0; i < car->m_nodes.size(); i++)
			for (size_t k = 0; CarModels::HasDistances(car->m_nodes[i].m_name) && k < car->m_nodes[i].m_lods.size(); k++)
			{
				const std::vector<int> &used = car->m_models[car->m_nodes[i].m_lods[k]].m_parts;
				for (size_t n = 0; n < used.size(); n++)
				{
					if (used[n] < 0 || (size_t)used[n] >= parts.size())
						return false;
					hasDistances[used[n]] = true;
				}
			}
	}
	// The nodes of a car have places of their own: only parts of the same model can meet
	std::vector<int> groups(parts.size());
	for (size_t i = 0; car && i < car->m_models.size(); i++)
		for (size_t k = 0; k < car->m_models[i].m_parts.size(); k++)
			if (car->m_models[i].m_parts[k] >= 0 && (size_t)car->m_models[i].m_parts[k] < groups.size())
				groups[car->m_models[i].m_parts[k]] = (int)i + 1;
	std::vector<RawPart> added;
	std::vector<int> instead[2];		// number of the part to draw at a distance
	for (int k = 0; k < 2; k++)
		for (size_t i = 0; i < parts.size(); i++)
			instead[k].push_back((int)i);

	// Points where parts with different vertices meet stay, or there would be gaps between them
	std::map<std::vector<int>, int> owners;		// place of a point: number of the vertices it belongs to, -1 when there are several
	for (size_t i = 0; i < parts.size(); i++)
		for (size_t k = 0; k < parts[i].m_used.size(); k++)
		{
			const RawBuffer &buffer = buffers[parts[i].m_used[k].first];
			size_t place = parts[i].m_used[k].second;
			if (buffer.m_type != BUFFER_VERTICES || buffer.m_elementSize < 12)
				continue;
			for (int j = 0; j < parts[i].m_header[2] && place + 12 <= buffer.m_size; j++, place += buffer.m_elementSize)
			{
				std::vector<int> point(4, groups[i]);
				memcpy(&point[0], buffer.m_data + place, 12);
				int owner = parts[i].m_used[k].first * 65536 + parts[i].m_used[k].second / buffer.m_elementSize;
				std::map<std::vector<int>, int>::iterator found = owners.insert(std::make_pair(point, owner)).first;
				if (found->second != owner)
					found->second = -1;
			}
		}

	std::map<std::vector<int>, std::pair<RawPart, int> > done;	// several parts can have the same triangles
	const size_t numParts = parts.size();
	// The PSP reads parts of a track while it drives. There the vertices of a buffer and their indices lie in turns, in cells of a few KB, so that a part is
	// one read. For that each buffer of vertices gets indices of its own right behind it. Three times the highest number and the first vertex start a cell
	enum { CELL_SIZE = 4096 };
	const bool isPaired = !car && !weathers.empty();
	const size_t numBuffers = buffers.size();
	std::vector<size_t> cellStarts(numBuffers);
	if (isPaired)
	{
		RawBuffer empty = {};
		buffers.resize(numBuffers * 3, empty);		// behind the old ones: with cells, and what is too much for the 16 bits of a first index
	}
	// The PSP reads parts of a track while it drives. What is seen together lies together, so that it is one read
	std::vector<std::pair<unsigned int, size_t> > order;
	for (size_t i = 0; i < numParts; i++)
		order.push_back(std::make_pair(car ? 0 : GetPlaceOnCurve(parts[i]), i));
	std::sort(order.begin(), order.end());
	for (size_t place = 0; place < numParts; place++)
	{
		const size_t i = order[place].second;
		RawPart &part = parts[i];
		RawBuffer *vertices = NULL, *indices = NULL;
		int *vertexPlace = NULL, *indexPlace = NULL;
		for (size_t k = 0; k < part.m_used.size(); k++)
		{
			RawBuffer &buffer = buffers[part.m_used[k].first];
			if (buffer.m_type == BUFFER_VERTICES)
			{
				vertices = &buffer;
				vertexPlace = &part.m_used[k].second;
			}
			else if (buffer.m_type == BUFFER_INDICES)
			{
				indices = &buffer;
				indexPlace = &part.m_used[k].second;
			}
		}
		if (!vertices)
			continue;
		int &numVertices = part.m_header[2], &numPrimitives = part.m_header[4], &type = part.m_header[5], &numIndices = part.m_header[6];
		totals.m_before += indices ? numIndices : numVertices;
		size_t size = vertices->m_elementSize, vertexSize = numVertices * size, indexSize = indices ? numIndices * 2 : 0;
		if (numVertices < 0 || numIndices < 0 || *vertexPlace + vertexSize > vertices->m_size || (indices && *indexPlace + indexSize > indices->m_size))
			return false;
		if (*vertexPlace % size)
			return false;
		std::vector<int> key(part.m_header + 1, part.m_header + 7);
		for (size_t k = 0; k < part.m_used.size(); k++)
		{
			key.push_back(part.m_used[k].first);
			key.push_back(part.m_used[k].second);
		}
		std::map<std::vector<int>, std::pair<RawPart, int> >::iterator same = done.find(key);
		if (same != done.end())
		{
			std::copy(same->second.first.m_header + 1, same->second.first.m_header + 7, part.m_header + 1);
			part.m_used = same->second.first.m_used;
			for (int k = 0; k < 2; k++)
				if (instead[k][same->second.second] != same->second.second)
					instead[k][i] = instead[k][same->second.second];
			totals.m_after += indices ? numIndices : numVertices;
			continue;
		}
		const char *from = vertices->m_data + *vertexPlace;
		// Indices count from the start of the buffer, here from the first vertex of the part
		int firstVertex = *vertexPlace / size;
		std::vector<unsigned short> own(indices ? numIndices : 0);
		for (size_t k = 0; k < own.size(); k++)
		{
			unsigned short index;
			memcpy(&index, indices->m_data + *indexPlace + k * 2, 2);
			if (index < firstVertex || index >= firstVertex + numVertices)
				return false;
			own[k] = index - firstVertex;
		}
		std::vector<unsigned char> locks(numVertices);
		for (int k = 0; k < numVertices && size >= 12; k++)
		{
			std::vector<int> point(4, groups[i]);
			memcpy(&point[0], from + k * size, 12);
			locks[k] = owners[point] == -1;
		}
		// The light is in the colors of the vertices. Without alpha these are numbers in the files of the weathers
		std::vector<unsigned int> colors;
		if ((part.m_header[3] & D3DFVF_DIFFUSE) && size >= 16)
		{
			size_t numWeathers = max((size_t)1, weathers.size());
			colors.resize(numVertices * numWeathers);
			for (size_t k = 0; k < colors.size(); k++)
			{
				memcpy(&colors[k], from + k / numWeathers * size + 12, 4);
				size_t place = (size_t)(colors[k] & 0xFFFFFF) * 4;
				if (colors[k] >> 24 != 0xFF && !weathers.empty() && place + 4 <= weathers[k % numWeathers].size())
					memcpy(&colors[k], &weathers[k % numWeathers][place], 4);
			}
		}
		SimpleMesh mesh;
		bool isNew = indices && (type == D3DPT_TRIANGLELIST || type == D3DPT_TRIANGLESTRIP) && !keptMaterials.count(part.m_header[1])
			&& SimplifyMesh(from, numVertices, (int)size, part.m_header[3], own.empty() ? NULL : &own[0], numIndices, type == D3DPT_TRIANGLESTRIP, locks.empty() ? NULL : &locks[0], colors.empty() ? NULL : &colors[0], colors.empty() ? 0 : colors.size() / numVertices, error, normalWeight, false, mesh);
		if (!isNew)
			totals.m_kept += indices ? numIndices : numVertices;
		// For a distance: the wider parts may gape a little, as a point of the screen covers more than that
		SimpleMesh far[2] = {};
		static const float FAR_ERRORS[2] = { 0.03f, 0.13f }, FAR_PART = 0.05f;
		// No more than a part of its size, or wheels get corners
		float least[3] = { 1e9f, 1e9f, 1e9f }, most[3] = { -1e9f, -1e9f, -1e9f }, extent = 0.0f;
		for (int k = 0; k < numVertices * 3 && size >= 12; k++)
		{
			float value;
			memcpy(&value, from + k / 3 * size + k % 3 * 4, 4);
			least[k % 3] = min(least[k % 3], value);
			most[k % 3] = max(most[k % 3], value);
		}
		for (int k = 0; k < 3; k++)
			extent = max(extent, most[k] - least[k]);
		for (int k = 0; k < 2 && indices && hasDistances[i] && (type == D3DPT_TRIANGLELIST || type == D3DPT_TRIANGLESTRIP); k++)
			SimplifyMesh(from, numVertices, (int)size, part.m_header[3], own.empty() ? NULL : &own[0], numIndices, type == D3DPT_TRIANGLESTRIP, NULL, NULL, 0, min(FAR_ERRORS[keptMaterials.count(part.m_header[1]) ? 0 : k], extent * FAR_PART * (k + 1)), normalWeight * 0.5f, k && !keptMaterials.count(part.m_header[1]), far[k]);		// the first one is the player's car: its skin must not slip
		// Everything moves to a new place, in the order of this loop
		if (isPaired && indices)
		{
			const size_t number = vertices - &buffers[0];
			size_t instead = numBuffers + number;
			if (buffers[instead].m_new.size() / 2 + 4 + numIndices > 65535 || buffers[instead + numBuffers].m_type)
				instead += numBuffers;
			RawBuffer &own = buffers[instead];
			if (!own.m_type)
			{
				own.m_type = BUFFER_INDICES;
				own.m_header[0] = indices->m_header[0];
				own.m_headerSize = 2;
				own.m_elementSize = 2;
			}
			for (size_t k = 0; k < part.m_used.size(); k++)
				if (&buffers[part.m_used[k].first] == indices)
					part.m_used[k].first = (int)instead;
			indices = &own;
			const size_t start = vertices->m_new.size();
			if (instead < numBuffers * 2 && (own.m_new.empty() || start - cellStarts[number] >= CELL_SIZE))
			{
				const unsigned short mark[4] = { 0xFFFF, 0xFFFF, 0xFFFF, (unsigned short)(start / size) };
				Append(own.m_new, mark, sizeof(mark));
				cellStarts[number] = start;
			}
		}
		*vertexPlace = (int)vertices->m_new.size();
		if (isNew && keepsVertices)
		{
			Append(vertices->m_new, from, vertexSize);
			own.resize(mesh.m_numIndices);
			for (int k = 0; k < mesh.m_numIndices; k++)
				own[k] = mesh.m_vertices[mesh.m_indices[k]];
		}
		else if (isNew)
		{
			for (int k = 0; k < mesh.m_numVertices; k++)
				Append(vertices->m_new, from + mesh.m_vertices[k] * size, size);
			numVertices = mesh.m_numVertices;
			own.assign(mesh.m_indices, mesh.m_indices + mesh.m_numIndices);
		}
		else
			Append(vertices->m_new, from, vertexSize);
		if (isNew)
		{
			numIndices = mesh.m_numIndices;
			numPrimitives = mesh.m_isStrip ? numIndices - 2 : numIndices / 3;
			type = mesh.m_isStrip ? D3DPT_TRIANGLESTRIP : D3DPT_TRIANGLELIST;
			FreeMesh(mesh);
		}
		if (indices)
		{
			int first = *vertexPlace / size;
			if (first + numVertices > 65536)
				return false;
			for (size_t k = 0; k < own.size(); k++)
				own[k] += first;
			*indexPlace = (int)indices->m_new.size();
			if (!own.empty())
				Append(indices->m_new, &own[0], own.size() * 2);
			int last = numIndices;
			for (int k = 0; k < 2; k++)
			{
				if (k)
					instead[k][i] = instead[0][i];
				if (!far[k].m_numIndices || far[k].m_numIndices > last * 0.85f)
					continue;
				last = far[k].m_numIndices;
				RawPart distantPart = part;
				distantPart.m_header[4] = far[k].m_isStrip ? last - 2 : last / 3;
				distantPart.m_header[5] = far[k].m_isStrip ? D3DPT_TRIANGLESTRIP : D3DPT_TRIANGLELIST;
				distantPart.m_header[6] = last;
				for (size_t n = 0; n < distantPart.m_used.size(); n++)
					if (&buffers[distantPart.m_used[n].first] == indices)
						distantPart.m_used[n].second = (int)indices->m_new.size();
				for (int n = 0; n < last; n++)
				{
					unsigned short index = (unsigned short)(first + far[k].m_vertices[far[k].m_indices[n]]);
					Append(indices->m_new, &index, 2);
				}
				instead[k][i] = (int)(numParts + added.size());
				added.push_back(distantPart);
			}
		}
		for (int k = 0; k < 2; k++)
			FreeMesh(far[k]);
		done[key] = std::make_pair(part, (int)i);
		totals.m_after += indices ? numIndices : numVertices;
	}

	parts.insert(parts.end(), added.begin(), added.end());
	for (size_t i = 0; car && i < car->m_nodes.size(); i++)
	{
		RawNode &node = car->m_nodes[i];
		if (!CarModels::HasDistances(node.m_name) || node.m_lods.size() != 1)
			continue;
		const RawModel model = car->m_models[node.m_lods[0]];
		for (int k = 0; k < 2; k++)
		{
			RawModel other = model;
			for (size_t n = 0; n < other.m_parts.size(); n++)
				other.m_parts[n] = instead[k][other.m_parts[n]];
			if (other.m_parts == model.m_parts)
				break;
			node.m_lods.push_back((int)car->m_models.size());
			car->m_models.push_back(other);
		}
	}

	std::vector<size_t> written;
	std::vector<int> numbers(buffers.size(), -1);
	for (size_t i = 0; i < numBuffers; i++)
		for (size_t k = i; k < buffers.size(); k += numBuffers)
			if (!isPaired || (buffers[k].m_type && (k >= numBuffers || buffers[k].m_type != BUFFER_INDICES || !buffers[k].m_new.empty())))
			{
				numbers[k] = (int)written.size();
				written.push_back(k);
			}
	AppendInt(out, (int)written.size());
	for (size_t i = 0; i < written.size(); i++)
	{
		RawBuffer &buffer = buffers[written[i]];
		bool isKept = buffer.m_type == BUFFER_MEMORY;
		size_t size = isKept ? buffer.m_size : buffer.m_new.size();
		// The game has 16 bits for the first vertex and the first index of a part
		if (!isKept && size / buffer.m_elementSize > 65536 && size > buffer.m_size)
			return false;
		totals.m_bytesBefore += buffer.m_size;
		totals.m_bytesAfter += size;
		AppendInt(out, buffer.m_type);
		buffer.m_header[1] = (int)(size / buffer.m_elementSize);
		Append(out, buffer.m_header, buffer.m_headerSize * 4);
		if (size)
			Append(out, isKept ? buffer.m_data : &buffer.m_new[0], size);
	}
	AppendInt(out, (int)parts.size());
	for (size_t i = 0; i < parts.size(); i++)
	{
		Append(out, parts[i].m_header, sizeof(parts[i].m_header));
		Append(out, parts[i].m_bounds, sizeof(parts[i].m_bounds));
		AppendInt(out, (int)parts[i].m_used.size());
		for (size_t k = 0; k < parts[i].m_used.size(); k++)
		{
			if (numbers[parts[i].m_used[k].first] < 0)
				return false;
			AppendInt(out, numbers[parts[i].m_used[k].first]);
			AppendInt(out, parts[i].m_used[k].second);
		}
	}
	return true;
}

// See TrackObjects::Load and ModelFile::Load, which only differ behind the parts
static bool ConvertModel(const Bytes &file, const std::vector<Bytes> &weathers, bool isCar, Bytes &out, Totals &totals)
{
	ByteReader in(file);
	in.ReadInt();
	int numMaterials = in.ReadInt();
	std::set<int> kept;
	for (int i = 0; i < numMaterials && !in.m_isBroken; i++)
	{
		in.ReadInt();
		in.SkipString();
		if (in.ReadInt())	// one with holes or that lets light through: leaves, fences
			kept.insert(i);
		in.Take(5 * 4 + 24 + 4 * 16 + 4);
		for (int k = 0; k < 3; k++)
			in.SkipString();
	}
	if (in.m_isBroken)
		return false;
	Append(out, &file[0], in.m_place);
	CarModels car;
	if (!SimplifyParts(in, out, kept, weathers, isCar ? &car : NULL, isCar ? 0.03f : 0.2f, isCar ? 0.02f : 0.1f, totals))
		return false;
	if (isCar)
		car.Write(out);
	if (in.m_place < file.size())
		Append(out, &file[in.m_place], file.size() - in.m_place);
	return true;
}

// Pictures that fill the screen have up to 1024 x 768 pixels, and reading one takes 5 MB in two pieces. False: it stays as it is
static bool ConvertPicture(const Bytes &file, Bytes &out)
{
	const int mostWidth = 512, mostHeight = 384, headerSize = 18;		// the screen has 480 x 272
	if (file.size() < (size_t)headerSize)
		return false;
	const unsigned char *header = (const unsigned char *)&file[0];
	const int width = header[12] | header[13] << 8, height = header[14] | header[15] << 8, size = header[16] / 8, start = headerSize + header[0];
	if (header[1] || header[2] != 2 || (size != 3 && size != 4) || width <= mostWidth || height <= mostHeight || file.size() < start + (size_t)width * height * size)
		return false;
	const unsigned char *pixels = header + start;
	out.assign(file.begin(), file.begin() + headerSize);
	out[0] = 0;
	out[12] = (char)mostWidth;
	out[13] = (char)(mostWidth >> 8);
	out[14] = (char)mostHeight;
	out[15] = (char)(mostHeight >> 8);
	for (int y = 0; y < mostHeight; y++)
		for (int x = 0; x < mostWidth; x++)
		{
			// The mean of what a new pixel covers, in parts of a pixel
			const int left = x * width, right = left + width, top = y * height, bottom = top + height;
			unsigned long long sums[4] = {}, whole = 0;
			for (int i = top / mostHeight; i * mostHeight < bottom; i++)
				for (int k = left / mostWidth; k * mostWidth < right; k++)
				{
					int across = std::min(right, (k + 1) * mostWidth) - std::max(left, k * mostWidth), down = std::min(bottom, (i + 1) * mostHeight) - std::max(top, i * mostHeight);
					unsigned int part = across * down;
					for (int c = 0; c < size; c++)
						sums[c] += pixels[(i * width + k) * size + c] * part;
					whole += part;
				}
			for (int c = 0; c < size; c++)
				out.push_back((char)((sums[c] + whole / 2) / whole));
		}
	return true;
}

// The skins of the cars have 1024 x 1024 pixels, the PSP draws 512 x 512 at most: without the largest level. False: it stays as it is
static bool ConvertSkin(const Bytes &file, Bytes &out)
{
	const size_t headerSize = 128;
	unsigned int header[headerSize / 4];
	if (file.size() < headerSize)
		return false;
	memcpy(header, &file[0], headerSize);
	const unsigned int height = header[3], width = header[4], levels = header[7], format = header[21];
	const unsigned int blockSize = format == 0x31545844 ? 8 : format == 0x33545844 || format == 0x35545844 ? 16 : 0;		// DXT1, DXT3, DXT5
	const size_t largest = (size_t)(width / 4) * (height / 4) * blockSize;
	if (header[0] != 0x20534444 || !blockSize || width != 1024 || height != 1024 || levels < 2 || file.size() <= headerSize + largest)
		return false;
	header[3] = height / 2;
	header[4] = width / 2;
	header[5] = largest / 4;
	header[7] = levels - 1;
	Append(out, header, headerSize);
	out.insert(out.end(), file.begin() + headerSize + largest, file.end());
	return true;
}

// The signs of the PlayStation's buttons. The picture with them is far too wide for the chip, and nothing else of it is drawn
static bool CutButtons(const Bytes &file, Bytes &out)
{
	enum { HEADER = 128, X = 48, Y = 192, WIDTH = 64, HEIGHT = 32, BLOCK = 16 };
	unsigned int header[HEADER / 4];
	if (file.size() < HEADER)
		return false;
	memcpy(header, &file[0], HEADER);
	const unsigned int height = header[3], width = header[4], row = width / 4 * BLOCK;
	const bool isPacked = header[21] == 0x33545844 || header[21] == 0x35545844;	// DXT3, DXT5
	if (header[0] != 0x20534444 || !isPacked || width != 1024 || height != 256 || file.size() < HEADER + row * (height / 4))
		return false;
	header[2] &= ~0x20000;		// no smaller pictures
	header[3] = HEIGHT;
	header[4] = WIDTH;
	header[5] = WIDTH / 4 * BLOCK * (HEIGHT / 4);
	header[7] = 0;
	header[27] &= ~0x400008;
	Append(out, header, HEADER);
	for (int y = Y / 4; y < (Y + HEIGHT) / 4; y++)
		Append(out, &file[HEADER + y * row + X / 4 * BLOCK], WIDTH / 4 * BLOCK);
	return true;
}

// The sky that windows show, a side of a cube. The PSP has a mirror of 32x32 pixels for it, so 16x16 are enough
static bool ShrinkSky(const Bytes &file, Bytes &out)
{
	enum { HEADER = 18, SIZE = 16 };
	if (file.size() < HEADER || file[1] || file[2] != 2 || file[16] != 24)
		return false;
	const unsigned char *header = (const unsigned char *)&file[0];
	const unsigned int width = header[12] | header[13] << 8, height = header[14] | header[15] << 8, start = HEADER + header[0], step = width / SIZE;
	if (width != height || width % SIZE || !step || file.size() < start + width * height * 3)
		return false;
	Append(out, &file[0], HEADER);
	out[0] = out[13] = out[15] = 0;
	out[12] = out[14] = SIZE;
	for (unsigned int i = 0; i < SIZE * SIZE * 3; i++)
	{
		unsigned int sum = 0;
		for (unsigned int j = 0; j < step * step; j++)
			sum += (unsigned char)file[start + ((i / 3 / SIZE * step + j / step) * width + i / 3 % SIZE * step + j % step) * 3 + i % 3];
		out.push_back((sum + step * step / 2) / (step * step));
	}
	return true;
}

static unsigned int HashName(const std::string &name)	// 0x4ff670
{
	unsigned int hash = name.size();
	int step = (name.size() >> 5) + 1;
	for (int i = name.size(); i >= step; i -= step)
		hash = hash ^ ((hash << 5) + (hash >> 2) + (unsigned char)name[i - 1]);
	return hash % BFS_HASH_SIZE;
}

// Not encrypted and not packed
static bool WriteArchive(const char *name, const std::map<std::string, Bytes> &files)
{
	std::vector<std::pair<unsigned int, std::string> > names;
	for (std::map<std::string, Bytes>::const_iterator i = files.begin(); i != files.end(); ++i)
		names.push_back(std::make_pair(HashName(i->first), i->first));
	std::sort(names.begin(), names.end());
	size_t place = 16 + names.size() * 4 + 4 + BFS_HASH_SIZE * 4;
	Bytes entries;
	std::vector<unsigned int> offsets, hashes(BFS_HASH_SIZE);
	for (size_t i = 0; i < names.size(); i++)
	{
		offsets.push_back(place + entries.size());
		if (!hashes[names[i].first])
			hashes[names[i].first] = i;
		hashes[names[i].first] += 0x10000;
		Bytes entry(0x16);
		unsigned int size = files.find(names[i].second)->second.size();
		unsigned short length = names[i].second.size();
		memcpy(&entry[0x08], &size, 4);
		memcpy(&entry[0x0C], &size, 4);
		memcpy(&entry[0x14], &length, 2);
		Append(entry, names[i].second.data(), length);
		Append(entries, &entry[0], entry.size());
	}
	entries.resize((entries.size() + 3) & ~3);
	unsigned int directorySize = place + entries.size(), next = (directorySize + 2047) & ~2047;
	for (size_t i = 0; i < names.size(); i++)
	{
		memcpy(&entries[offsets[i] - place + 4], &next, 4);
		next = (next + files.find(names[i].second)->second.size() + 2047) & ~2047;
	}
	FILE *out = fopen(name, "wb");
	if (!out)
		return false;
	unsigned int header[4] = { 0x31736662, 0x20040505, directorySize, (unsigned int)names.size() }, hashSize = BFS_HASH_SIZE;
	bool written = fwrite(header, 16, 1, out) == 1 && (names.empty() || fwrite(&offsets[0], 4, names.size(), out) == names.size()) && fwrite(&hashSize, 4, 1, out) == 1
		&& fwrite(&hashes[0], 4, BFS_HASH_SIZE, out) == BFS_HASH_SIZE && (entries.empty() || fwrite(&entries[0], entries.size(), 1, out) == 1);
	for (size_t i = 0; i < names.size() && written; i++)
	{
		const Bytes &data = files.find(names[i].second)->second;
		const char zeros[2048] = {};
		size_t gap = -ftell(out) & 2047;
		written = fwrite(zeros, 1, gap, out) == gap && fwrite(&data[0], 1, data.size(), out) == data.size();
	}
	return (fclose(out) == 0) && written;
}

bool MakePspData(const char *name)
{
	std::set<std::string> names;
	for (unsigned int i = 0; i < g_bfsManager->m_archives.GetCount(); i++)
	{
		BfsArchive *archive = g_bfsManager->m_archives[i];
		for (unsigned int j = 0; j < archive->m_numEntries; j++)
		{
			BfsEntry *entry = (BfsEntry *)(archive->m_directory + archive->m_entryOffsets[j]);
			names.insert(std::string(entry->m_name, entry->m_nameLength));
		}
	}
	std::map<std::string, Bytes> files;
	for (std::set<std::string>::iterator i = names.begin(); i != names.end(); ++i)
	{
		const std::string ending = "/geometry/track_geom.w32";
		// Drivers as well: their colors are numbers of bones, which vertices that stay as they are keep
		bool isCar = (!i->compare(0, 10, "data/cars/") || !i->compare(0, 21, "data/drivers/ragdoll/")) && i->size() > 4 && !i->compare(i->size() - 4, 4, ".bgm");
		const bool isPicture = !i->compare(0, 10, "data/menu/") && i->size() > 4 && !i->compare(i->size() - 4, 4, ".tga");
		if (i->size() > 4 && !i->compare(i->size() - 4, 4, ".dds"))
		{
			File file(i->c_str(), STREAM_READ | FILE_UNK8);
			Bytes data(file.GetSize()), packed(512 << 10);
			if (!data.empty())
				file.Read(&data[0], data.size());
			file.Close();
			const unsigned int size = data.empty() ? 0 : PortPackPicture(&data[0], data.size(), i->compare(0, 12, "data/tracks/") || !i->compare(0, 17, "data/tracks/menu/"), &packed[0], packed.size());
			packed.resize(std::min<size_t>(size, packed.size()));
			if (!packed.empty())
				files[i->substr(0, i->size() - 3) + "psp"].swap(packed);
		}
		const bool isSong = !i->compare(0, 11, "data/music/") && i->size() > 4 && !i->compare(i->size() - 4, 4, ".ogg");
		if (isSong || (i->size() > 4 && !i->compare(i->size() - 4, 4, ".wav")))
		{
			File file(i->c_str(), STREAM_READ | FILE_UNK8);
			Bytes data(file.GetSize()), packed(data.size() * (isSong ? 4 : 1) + 100);
			if (!data.empty())
				file.Read(&data[0], data.size());
			file.Close();
			packed.resize(data.empty() ? 0 : PortPackSound(&data[0], data.size(), &packed[0], packed.size()));
			if (!packed.empty())
				files[*i].swap(packed);
			continue;
		}
		int car, skin, length = 0;		// one that the menu reads whole
		const bool isSkin = sscanf(i->c_str(), "data/cars/car_%d/skin%d.dds%n", &car, &skin, &length) == 2 && length == (int)i->size();
		const bool isSky = !i->compare(0, 28, "data/tracks/shared/cubemaps/") && i->size() > 4 && !i->compare(i->size() - 4, 4, ".tga");
		if (isPicture || isSkin || isSky)
		{
			File file(i->c_str(), STREAM_READ | FILE_UNK8);
			Bytes data(file.GetSize()), converted;
			if (!data.empty())
				file.Read(&data[0], data.size());
			file.Close();
			if (isSkin ? ConvertSkin(data, converted) : isSky ? ShrinkSky(data, converted) : ConvertPicture(data, converted))
				files[*i].swap(converted);
			continue;
		}
		if (!isCar && (i->size() < ending.size() || i->compare(i->size() - ending.size(), ending.size(), ending)))
		{
			// The rest of what a race reads, only unpacked: that takes the PSP longer than to read more
			const std::string kind = i->size() > 4 ? i->substr(i->size() - 4) : "";
			if ((!i->compare(0, 12, "data/tracks/") || !i->compare(0, 10, "data/cars/")) && (kind == ".gen" || kind == ".raw" || kind == ".w32" || kind == ".dat"))
			{
				File file(i->c_str(), STREAM_READ | FILE_UNK8);
				Bytes &data = files[*i];
				data.resize(file.GetSize());
				if (!data.empty())
					file.Read(&data[0], data.size());
			}
			continue;
		}
		File file(i->c_str(), STREAM_READ | FILE_UNK8);
		Bytes data(file.GetSize()), converted;
		if (!data.empty())
			file.Read(&data[0], data.size());
		file.Close();
		std::vector<Bytes> weathers;
		const std::string folder = isCar ? *i : i->substr(0, i->size() - ending.size() + 1);
		for (std::set<std::string>::iterator j = names.lower_bound(folder); !isCar && j != names.end() && !j->compare(0, folder.size(), folder); ++j)
			if (j->find("/vertexcolors_w") != std::string::npos && weathers.size() < 6)
			{
				File colorFile(j->c_str(), STREAM_READ | FILE_UNK8);
				weathers.push_back(Bytes(colorFile.GetSize()));
				if (!weathers.back().empty())
					colorFile.Read(&weathers.back()[0], weathers.back().size());
			}
		Totals totals = {};
		if (data.empty() || !ConvertModel(data, weathers, isCar, converted, totals))
		{
			printf("%s: stays as it is\n", i->c_str());
			continue;
		}
		printf("%s: %u to %u vertices to draw (%u not touched), buffers %u to %u KB, %u weathers\n", i->c_str(), totals.m_before, totals.m_after, totals.m_kept, totals.m_bytesBefore >> 10, totals.m_bytesAfter >> 10, (unsigned int)weathers.size());
		files[*i].swap(converted);
	}
	if (names.count("data/menu/menucommon.dds"))
	{
		File file("data/menu/menucommon.dds", STREAM_READ | FILE_UNK8);
		Bytes data(file.GetSize()), converted;
		if (!data.empty())
			file.Read(&data[0], data.size());
		file.Close();
		if (CutButtons(data, converted))
			files["data/menu/psp_buttons.dds"].swap(converted);
	}
	bool written = WriteArchive(name, files);
	printf(written ? "%s: %u files\n" : "cannot write %s\n", name, (unsigned int)files.size());
	return written;
}
#endif
