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
struct Totals { unsigned int m_before, m_after, m_kept, m_bytesBefore, m_bytesAfter; };

// The same up to the parts in the files of tracks and of models. keepsVertices: only the triangles change, for cars, as crash.dat has a place for each vertex. Returns false when there is something unknown in it, the file stays as it is then
static bool SimplifyParts(ByteReader &in, Bytes &out, const std::set<int> &keptMaterials, const std::vector<Bytes> &weathers, bool keepsVertices, float error, float normalWeight, Totals &totals)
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
				std::vector<int> point(3);
				memcpy(&point[0], buffer.m_data + place, 12);
				int owner = parts[i].m_used[k].first * 65536 + parts[i].m_used[k].second / buffer.m_elementSize;
				std::map<std::vector<int>, int>::iterator found = owners.insert(std::make_pair(point, owner)).first;
				if (found->second != owner)
					found->second = -1;
			}
		}

	std::map<std::vector<int>, RawPart> done;	// several parts can have the same triangles
	for (size_t i = 0; i < parts.size(); i++)
	{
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
		std::map<std::vector<int>, RawPart>::iterator same = done.find(key);
		if (same != done.end())
		{
			std::copy(same->second.m_header + 1, same->second.m_header + 7, part.m_header + 1);
			part.m_used = same->second.m_used;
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
			std::vector<int> point(3);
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
			&& SimplifyMesh(from, numVertices, (int)size, part.m_header[3], own.empty() ? NULL : &own[0], numIndices, type == D3DPT_TRIANGLESTRIP, locks.empty() ? NULL : &locks[0], colors.empty() ? NULL : &colors[0], colors.empty() ? 0 : colors.size() / numVertices, error, normalWeight, mesh);
		if (!isNew)
			totals.m_kept += indices ? numIndices : numVertices;
		// Everything moves to a new place, in the order of the parts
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
		}
		done[key] = part;
		totals.m_after += indices ? numIndices : numVertices;
	}

	AppendInt(out, (int)buffers.size());
	for (size_t i = 0; i < buffers.size(); i++)
	{
		RawBuffer &buffer = buffers[i];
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
			AppendInt(out, parts[i].m_used[k].first);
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
	if (!SimplifyParts(in, out, kept, weathers, isCar, isCar ? 0.03f : 0.2f, isCar ? 0.02f : 0.1f, totals))
		return false;
	if (in.m_place < file.size())
		Append(out, &file[in.m_place], file.size() - in.m_place);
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
		bool isCar = !i->compare(0, 10, "data/cars/") && i->size() > 4 && !i->compare(i->size() - 4, 4, ".bgm");
		if (!isCar && (i->size() < ending.size() || i->compare(i->size() - ending.size(), ending.size(), ending)))
			continue;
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
	bool written = WriteArchive(name, files);
	printf(written ? "%s: %u files\n" : "cannot write %s\n", name, (unsigned int)files.size());
	return written;
}
#endif
