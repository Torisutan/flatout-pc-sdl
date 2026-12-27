// File name: inferred, see SectorTree.h.
#include "File.h"
#include "SectorTree.h"
#ifdef __PSP__
#include "tempfile.h"
#endif

// port: a box and a group as they stand in the file, with 32 bits in the place of the pointer
struct SectorBoxData
{
	Vector3 m_center;
	Vector3 m_halfSize;
	unsigned int m_index;
	unsigned int m_unused;
};
struct SectorGroupData
{
	Vector3 m_center;
	Vector3 m_halfSize;
	unsigned int m_offset;	// bytes from the start of the array
	int m_numSectors;
};

static void ReadSectorBoxes(File &file, SectorBox *boxes, int count)
{
	SectorBoxData *data = (SectorBoxData *)malloc(count * sizeof(SectorBoxData));
	file.Read(data, count * sizeof(SectorBoxData));
	for (int i = 0; i < count; i++)
	{
		boxes[i].m_center = data[i].m_center;
		boxes[i].m_halfSize = data[i].m_halfSize;
		boxes[i].m_index = data[i].m_index;
		boxes[i].m_sector = NULL;		// the loader of the track or of the plants sets it
	}
	free(data);
}

// FUNCTION: FLATOUT 0x004d1620
// name: inferred - reads both arrays and turns the offsets of the groups into pointers
void SectorTree::Load(const char *name)
{
	File file;
	file.Open(name, STREAM_READ | FILE_UNK8);
	int data[4];
	file.Read(data, 3 * sizeof(int));
	m_numSectors = data[2];
	m_sectors = (SectorBox *)malloc(m_numSectors * sizeof(SectorBox));
	ReadSectorBoxes(file, m_sectors, m_numSectors);
	file.Read(data, sizeof(int));
	m_numGroups = data[0];
	m_groups = (SectorGroup *)malloc(m_numGroups * sizeof(SectorGroup));
	SectorGroupData *groups = (SectorGroupData *)malloc(m_numGroups * sizeof(SectorGroupData));
	file.Read(groups, m_numGroups * sizeof(SectorGroupData));
	for (int i = 0; i < m_numGroups; i++)
	{
		m_groups[i].m_center = groups[i].m_center;
		m_groups[i].m_halfSize = groups[i].m_halfSize;
		m_groups[i].m_numSectors = groups[i].m_numSectors;
		if (groups[i].m_numSectors)
			m_groups[i].m_sectors = m_sectors + groups[i].m_offset / sizeof(SectorBoxData);
		else
			m_groups[i].m_groups = m_groups + groups[i].m_offset / sizeof(SectorGroupData);
	}
	free(groups);
}

#ifdef __PSP__	// port: a lookup needs few of the nodes, and the next one mostly the same
class NodePages
{
public:
	const PackedCellNode *Get(const VisibilitySet *set, unsigned int index)
	{
		if (m_place != set->m_nodesPlace)
			Forget(set->m_nodesPlace);
		unsigned int number = index / NODES, oldest = 0;
		if ((index + 1) * sizeof(PackedCellNode) > set->m_nodesSize)
			return NULL;
		m_time++;
		for (unsigned int i = 0; i < COUNT; i++)
		{
			if (m_pages[i].m_number == (int)number)
			{
				m_pages[i].m_time = m_time;
				return &m_pages[i].m_nodes[index % NODES];
			}
			if (m_pages[i].m_time < m_pages[oldest].m_time)
				oldest = i;
		}
		Page &page = m_pages[oldest];
		unsigned int start = number * sizeof(page.m_nodes), size = set->m_nodesSize - start;
		if (size > sizeof(page.m_nodes))
			size = sizeof(page.m_nodes);
		bool isRead = GetDataFile().Read(set->m_nodesPlace + start, page.m_nodes, size);
		page.m_number = isRead ? (int)number : -1;
		page.m_time = isRead ? m_time : 0;
		return isRead ? &page.m_nodes[index % NODES] : NULL;
	}
	void Forget(unsigned int place)
	{
		m_place = place;
		for (int i = 0; i < COUNT; i++)
		{
			m_pages[i].m_number = -1;
			m_pages[i].m_time = 0;
		}
	}

private:
	enum { NODES = 32, COUNT = 64 };
	struct Page
	{
		int m_number;
		unsigned int m_time;
		PackedCellNode m_nodes[NODES];
	};
	Page m_pages[COUNT];
	unsigned int m_place, m_time;
};
static NodePages s_nodePages;
void ForgetNodes() { s_nodePages.Forget(TempFile::NOWHERE); }
#endif

// FUNCTION: FLATOUT 0x004d1790
// name: inferred - goes down the tree to the cell of a point
int FindCell(const VisibilitySet *set, const Vector3 &point)
{
#ifdef __PSP__	// port
	bool hasNodes = set->m_nodes || set->m_nodesSize;
#else
	bool hasNodes = set->m_nodes != NULL;
#endif
	if (!hasNodes || point.x < set->m_min.x || point.x > set->m_max.x || point.y < set->m_min.y || point.y > set->m_max.y
		|| point.z < set->m_min.z || point.z > set->m_max.z)
		return NO_CELL;
	unsigned int cell;
#ifdef __PSP__	// port
	if (!set->m_nodes)
	{
		const PackedCellNode *node = s_nodePages.Get(set, 0);
		while (node && !(node->m_cell & CELL_LEAF))
		{
			float x = node->m_normal[0] * (1.0f / 32767.0f);
			float y = node->m_normal[1] * (1.0f / 32767.0f);
			float z = node->m_normal[2] * (1.0f / 32767.0f);
			if (x * point.x + y * point.y + z * point.z + node->m_distance <= 0.0f)
				node = s_nodePages.Get(set, node->m_children[0] - 1);
			else
				node = s_nodePages.Get(set, node->m_children[1] - 1);
		}
		return node ? node->m_cell & NO_CELL : NO_CELL;
	}
#endif
	if (set->m_flags & 1)
	{
		const PackedCellNode *nodes = (const PackedCellNode *)set->m_nodes;
		const PackedCellNode *node = nodes;
		while (!(node->m_cell & CELL_LEAF))
		{
			float x = node->m_normal[0] * (1.0f / 32767.0f);
			float y = node->m_normal[1] * (1.0f / 32767.0f);
			float z = node->m_normal[2] * (1.0f / 32767.0f);
			if (x * point.x + y * point.y + z * point.z + node->m_distance <= 0.0f)
				node = &nodes[node->m_children[0] - 1];
			else
				node = &nodes[node->m_children[1] - 1];
		}
		cell = node->m_cell & NO_CELL;
	}
	else
	{
		const CellNode *nodes = (const CellNode *)set->m_nodes;
		const CellNode *node = nodes;
		while (!(node->m_cell & CELL_LEAF))
		{
			if (node->m_normal.x * point.x + node->m_normal.y * point.y + node->m_normal.z * point.z + node->m_distance <= 0.0f)
				node = &nodes[node->m_children[0] - 1];
			else
				node = &nodes[node->m_children[1] - 1];
		}
		cell = node->m_cell & NO_CELL;
	}
	return cell;
}

// FUNCTION: FLATOUT 0x004d1900
// name: inferred - sets the bits of the sectors that can be seen from the cell, all of them if the cell is unknown
void GetVisibleSectors(const VisibilitySet *set, int cell, unsigned int *visible)
{
	int numSectors = set->m_numSectors;
	if ((unsigned int)cell >= set->m_numCells)
	{
		memset(visible, 0xFF, (numSectors + 7) >> 3);
		return;
	}
	if (set->m_rows[cell] == -1)
		return;
	int row = set->m_rows[cell] * set->m_rowSize;
	const unsigned char *bits = set->m_bits;
#ifdef __PSP__	// port: only this row comes into memory
	unsigned char *read = NULL;
	if (!bits)
	{
		unsigned int start = row >> 3, size = ((row + set->m_rowSize + 7) >> 3) - start;
		read = (unsigned char *)malloc(size);
		if (!read || !GetDataFile().Read(set->m_bitsPlace + start, read, size))
		{
			free(read);
			memset(visible, 0xFF, (numSectors + 7) >> 3);
			return;
		}
		bits = read;
		row &= 7;
	}
#endif
	for (int i = 0; i < numSectors; i++)
	{
		int column = set->m_columns[i];
		if (column >= 0)
		{
			int bit = column + row;
			if (bits[bit >> 3] & (1 << (bit & 7)))
				visible[i >> 5] |= 1 << (i & 31);
		}
	}
#ifdef __PSP__
	free(read);
#endif
}

// FUNCTION: FLATOUT 0x004d19b0
// name: inferred - see PlantTree
void PlantTree::Load(const char *name)
{
	File file;
	file.Open(name, STREAM_READ | FILE_UNK8);
	int data[8];
	file.Read(data, 4 * sizeof(int));
	int numBoxes = data[3];
	m_boxes = new SectorBox[numBoxes];
	ReadSectorBoxes(file, m_boxes, numBoxes);
	file.Read(data, sizeof(int));
	file.Read(&m_min, sizeof(m_min));
	file.Read(&m_max, sizeof(m_max));
	file.Read(data, sizeof(int));
	int numNodes = data[0];
	m_nodes = (TreeNode *)malloc(numNodes * sizeof(TreeNode));
	file.Read(m_nodes, numNodes * sizeof(TreeNode));
	m_numNodes = numNodes;
	m_numBoxes = numBoxes;
	file.Close();
}
