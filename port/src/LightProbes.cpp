// Light of the sky and of the ground for what moves, see probes.h
#include <algorithm>
#include <atomic>
#include <cmath>
#include <math.h>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>
#include "../include/probes.h"
#include "Port.h"
#include "WideTree.h"

namespace
{

const float CELL = 4.0f, HEIGHTS[2] = { 0.7f, 4.0f }, SAME_FLOOR = 1.5f, FAR = 400.0f;
const int NUM_RAYS = 64, IN_LEAF = 4, NUM_BINS = 12;

struct Vec
{
	float x, y, z;
	float operator[](int i) const { return (&x)[i]; }
};
Vec operator+(Vec a, Vec b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
Vec operator-(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
Vec operator*(Vec a, Vec b) { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
Vec operator*(Vec a, float b) { return { a.x * b, a.y * b, a.z * b }; }
float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec Cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
Vec Least(Vec a, Vec b) { return { std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z) }; }
Vec Most(Vec a, Vec b) { return { std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z) }; }
Vec Load(const float *a) { return { a[0], a[1], a[2] }; }

struct Box
{
	Vec m_low = { 1.0e30f, 1.0e30f, 1.0e30f }, m_high = { -1.0e30f, -1.0e30f, -1.0e30f };
	void Add(Vec a) { m_low = Least(m_low, a); m_high = Most(m_high, a); }
	void Add(const Box &a) { m_low = Least(m_low, a.m_low); m_high = Most(m_high, a.m_high); }
	float GetArea() const
	{
		const Vec size = m_high - m_low;
		return size.x < 0.0f ? 0.0f : size.x * size.y + size.y * size.z + size.z * size.x;
	}
};
struct Triangle
{
	Vec m_start, m_a, m_b, m_color;
	float m_density;
};
struct Node
{
	Box m_box;
	int m_first, m_count;		// triangles, or with a count of 0 the first of the two nodes below
};

class Tree
{
public:
	void Build(const std::vector<ProbeTriangle> &triangles)
	{
		const size_t count = triangles.size();
		m_boxes.resize(count);
		m_order.resize(count);
		for (size_t i = 0; i < count; i++)
		{
			for (const auto &corner : triangles[i].m_corners)
				m_boxes[i].Add(Load(corner));
			m_order[i] = (int)i;
		}
		m_nodes.reserve(count);
		m_nodes.push_back({ {}, 0, (int)count });
		for (size_t i = 0; i < m_nodes.size(); i++)
			Split(i);
		m_triangles.reserve(count);
		for (int i : m_order)
		{
			const ProbeTriangle &from = triangles[i];
			const Vec start = Load(from.m_corners[0]);
			m_triangles.push_back({ start, Load(from.m_corners[1]) - start, Load(from.m_corners[2]) - start, Load(from.m_color), from.m_density });
		}
		m_boxes = {};
		m_order = {};
		m_wideNodes.clear();
		m_wideLeaves.clear();
		if (count)
			MakeWide(0);
		m_nodes = {};
	}
	const Triangle *Trace(Vec from, Vec to, float &distance, uint32_t number, bool any) const
	{
#ifdef WIDE_TREES
		static const TraceFunction trace = __builtin_cpu_supports("avx2") ? TraceWideAvx2 : TraceWide;
#else
		const TraceFunction trace = TraceWide;
#endif
		WideRay ray = { { from.x, from.y, from.z }, { to.x, to.y, to.z }, distance, number, any };
		const int found = m_wideNodes.empty() ? -1 : trace(m_wideNodes.data(), m_wideLeaves.data(), ray);
		distance = ray.m_distance;
		return found < 0 ? nullptr : &m_triangles[found];
	}
	const std::vector<Triangle> &GetTriangles() const { return m_triangles; }

private:
	enum { WIDE = 8 };
	// How many triangles are below a node. They follow each other
	int Count(int number, int &first) const
	{
		const Node &node = m_nodes[number];
		if (node.m_count)
		{
			first = node.m_first;
			return node.m_count;
		}
		int ignored;
		const int left = Count(node.m_first, first);
		return left + Count(node.m_first + 1, ignored);
	}
	int MakeLeaf(int first, int count)
	{
		WideLeaf leaf = {};
		leaf.m_first = first;
		for (int i = 0; i < count; i++)
		{
			const Triangle &triangle = m_triangles[first + i];
			for (int axis = 0; axis < 3; axis++)
			{
				leaf.m_start[axis][i] = triangle.m_start[axis];
				leaf.m_a[axis][i] = triangle.m_a[axis];
				leaf.m_b[axis][i] = triangle.m_b[axis];
			}
			leaf.m_density[i] = triangle.m_density < 1.0f ? triangle.m_density * 1024.0f : 2048.0f;
			leaf.m_chance[i] = (uint32_t)(first + i) * 2246822519u;
			leaf.m_hasHoles |= triangle.m_density < 1.0f;
		}
		m_wideLeaves.push_back(leaf);
		return ~((int)m_wideLeaves.size() - 1);
	}
	// Takes the nodes below one apart, the largest first, until there are eight
	int MakeWide(int number)
	{
		int below[WIDE] = { number }, size = 1;
		while (size < WIDE)
		{
			int largest = -1;
			for (int i = 0; i < size; i++)
			{
				if (!m_nodes[below[i]].m_count && (largest < 0 || m_nodes[below[i]].m_box.GetArea() > m_nodes[below[largest]].m_box.GetArea()))
					largest = i;
			}
			if (largest < 0)
				break;
			const int first = m_nodes[below[largest]].m_first;
			below[largest] = first;
			below[size++] = first + 1;
		}
		const int made = (int)m_wideNodes.size();
		m_wideNodes.push_back({});
		for (int i = 0; i < WIDE; i++)
		{
			const Box box = i < size ? m_nodes[below[i]].m_box : Box();
			int first = 0;
			const int count = i < size ? Count(below[i], first) : 0, next = i >= size ? 0 : count <= WIDE ? MakeLeaf(first, count) : MakeWide(below[i]);
			WideNode &node = m_wideNodes[made];
			for (int axis = 0; axis < 3; axis++)
			{
				node.m_low[axis][i] = i < size ? box.m_low[axis] : NAN;		// every comparison with it is wrong
				node.m_high[axis][i] = i < size ? box.m_high[axis] : NAN;
			}
			node.m_next[i] = next;
		}
		return made;
	}
	Vec GetMiddle(int i) const { return (m_boxes[i].m_low + m_boxes[i].m_high) * 0.5f; }
	void Split(size_t number)
	{
		const int first = m_nodes[number].m_first, count = m_nodes[number].m_count;
		Box box, middles;
		for (int i = first; i < first + count; i++)
		{
			box.Add(m_boxes[m_order[i]]);
			middles.Add(GetMiddle(m_order[i]));
		}
		m_nodes[number].m_box = box;
		if (count <= IN_LEAF)
			return;
		const Vec size = middles.m_high - middles.m_low;
		const int axis = size.x > size.y ? (size.x > size.z ? 0 : 2) : (size.y > size.z ? 1 : 2);
		int half = first + count / 2;
		if (size[axis] > 1.0e-6f)
		{
			struct { Box m_box; int m_count = 0; } bins[NUM_BINS];
			auto getBin = [&](int i) { return std::min(NUM_BINS - 1, (int)((GetMiddle(i)[axis] - middles.m_low[axis]) / size[axis] * NUM_BINS)); };
			for (int i = first; i < first + count; i++)
			{
				auto &bin = bins[getBin(m_order[i])];
				bin.m_box.Add(m_boxes[m_order[i]]);
				bin.m_count++;
			}
			float costs[NUM_BINS] = {}, least = 1.0e30f;
			Box sum;
			int number = 0, best = 1;
			for (int i = NUM_BINS - 1; i > 0; i--)
			{
				sum.Add(bins[i].m_box);
				number += bins[i].m_count;
				costs[i] = sum.GetArea() * number;
			}
			sum = {};
			number = 0;
			for (int i = 1; i < NUM_BINS; i++)
			{
				sum.Add(bins[i - 1].m_box);
				number += bins[i - 1].m_count;
				if (number && number < count && costs[i] + sum.GetArea() * number < least)
				{
					least = costs[i] + sum.GetArea() * number;
					best = i;
				}
			}
			half = (int)(std::partition(m_order.begin() + first, m_order.begin() + first + count, [&](int i) { return getBin(i) < best; }) - m_order.begin());
		}
		if (half == first || half == first + count)
			half = first + count / 2;
		const int below = (int)m_nodes.size();
		m_nodes[number].m_first = below;
		m_nodes[number].m_count = 0;
		m_nodes.push_back({ {}, first, half - first });
		m_nodes.push_back({ {}, half, first + count - half });
	}

	std::vector<Node> m_nodes;		// while it is built
	std::vector<WideNode> m_wideNodes;
	std::vector<WideLeaf> m_wideLeaves;
	std::vector<Triangle> m_triangles;
	std::vector<Box> m_boxes;
	std::vector<int> m_order;
};

// On all cores
template <class Work> void WorkTogether(const Work &work)
{
	std::vector<std::thread> threads;
	for (unsigned int i = 1; i < std::clamp(std::thread::hardware_concurrency(), 1u, 16u); i++)
		threads.emplace_back(work);
	work();
	for (std::thread &thread : threads)
		thread.join();
}

struct Values { float m_values[NUM_PROBE_CONSTANTS][4]; };		// a color each has the mean in x, then how it changes along the three axes
struct Floor
{
	float m_y;
	Values m_light[2];
};

class Probes
{
public:
	void Start(std::vector<ProbeTriangle> &triangles, const ProbeLight &light)
	{
		Clear();
		m_input.swap(triangles);
		m_light = light;
		if (!m_input.empty())
			m_thread = std::thread([this] { Run(); });
	}
	void Clear()
	{
		if (m_thread.joinable())
			m_thread.join();
		m_isDone = false;
		m_columns.clear();
		m_floors.clear();
	}
	bool Get(Vec place, Values &result)
	{
		if (!m_isDone && !IsReplay())		// they come a little later then
			return false;
		if (m_thread.joinable())
			m_thread.join();
		if (m_floors.empty())
			return false;
		result = {};
		const float x = place.x / CELL - 0.5f, z = place.z / CELL - 0.5f;
		const int left = (int)std::floor(x), front = (int)std::floor(z);
		float sum = 0.0f;
		for (int i = 0; i < 4; i++)
		{
			const int column = GetColumn(left + (i & 1), front + (i >> 1));
			if (column < 0)
				continue;
			const Floor *best = nullptr;
			for (int j = m_columns[column]; j < m_columns[column + 1]; j++)		// from the lowest up
			{
				if (!best || m_floors[j].m_y <= place.y + 0.5f)
					best = &m_floors[j];
			}
			if (!best || std::fabs(place.y - best->m_y) > 15.0f)
				continue;
			const float partX = x - left, partZ = z - front, weight = (i & 1 ? partX : 1.0f - partX) * (i >> 1 ? partZ : 1.0f - partZ);
			const float high = std::clamp((place.y - best->m_y - HEIGHTS[0]) / (HEIGHTS[1] - HEIGHTS[0]), 0.0f, 1.0f);
			for (int j = 0; j < NUM_PROBE_CONSTANTS * 4; j++)
				result.m_values[j / 4][j % 4] += weight * (best->m_light[0].m_values[j / 4][j % 4] * (1.0f - high) + best->m_light[1].m_values[j / 4][j % 4] * high);
			sum += weight;
		}
		if (sum < 0.01f)
			return false;
		for (int j = 0; j < NUM_PROBE_CONSTANTS * 4; j++)
			result.m_values[j / 4][j % 4] /= sum;
		return true;
	}

private:
	int GetColumn(int x, int z) const
	{
		x -= m_left;
		z -= m_front;
		return x < 0 || z < 0 || x >= m_width || z >= m_depth ? -1 : z * m_width + x;
	}
	void Run()
	{
		Calculate();
		m_isDone = true;
	}
	void Calculate()
	{
		FindFloors();
		Tree tree;
		tree.Build(m_input);
		m_input = {};
		// The same directions everywhere, evenly on the ball
		Vec rays[NUM_RAYS];
		for (int i = 0; i < NUM_RAYS; i++)
		{
			const float y = 1.0f - (2.0f * i + 1.0f) / NUM_RAYS, size = std::sqrt(1.0f - y * y), angle = i * 2.39996323f;
			rays[i] = { cosf(angle) * size, y, sinf(angle) * size };
		}
		const Vec sunDirection = Load(m_light.m_sunDirection), sun = Load(m_light.m_sun);
		// What an open field gives, with ground as it is here on average
		Vec ground = { 0.0f, 0.0f, 0.0f };
		float area = 0.0f;
		for (const Triangle &triangle : tree.GetTriangles())
		{
			const Vec normal = Cross(triangle.m_a, triangle.m_b);
			if (triangle.m_density == 1.0f)
			{
				ground = ground + triangle.m_color * std::fabs(normal.y);
				area += std::fabs(normal.y);
			}
		}
		ground = ground * (1.0f / std::max(area, 1.0f));
		ground = ground * (sun * std::max(sunDirection.y, 0.0f) + Vec{ 1.0f, 1.0f, 1.0f });
		Vec open[NUM_RAYS], openSides[6];
		for (int i = 0; i < NUM_RAYS; i++)
			open[i] = rays[i].y > 0.0f ? Vec{ 1.0f, 1.0f, 1.0f } : ground;
		GetSides(rays, open, openSides);

		std::atomic<size_t> next{ 0 };
		auto work = [&]
		{
			for (size_t i; (i = next.fetch_add(64)) < m_floors.size(); )
			{
				for (size_t j = i; j < std::min(i + 64, m_floors.size()); j++)
				{
					for (int height = 0; height < 2; height++)
					{
						const Vec place = { m_places[j].x, m_floors[j].m_y + HEIGHTS[height], m_places[j].z };
						Vec seen[NUM_RAYS], sides[6];
						for (int ray = 0; ray < NUM_RAYS; ray++)
						{
							float distance = FAR;
							const uint32_t number = (uint32_t)(j * NUM_RAYS + ray);
							const Triangle *hit = tree.Trace(place, rays[ray], distance, number, false);
							if (!hit)
							{
								seen[ray] = open[ray];
								continue;
							}
							Vec normal = Cross(hit->m_a, hit->m_b);
							normal = normal * ((Dot(normal, rays[ray]) > 0.0f ? -1.0f : 1.0f) / std::max(std::sqrt(Dot(normal, normal)), 1.0e-9f));
							const float facing = Dot(normal, sunDirection);
							Vec light = Vec{ 1.0f, 1.0f, 1.0f } * (0.5f + 0.3f * normal.y);		// of the sky, not followed further
							float far = FAR;
							if (facing > 0.0f && !tree.Trace(place + rays[ray] * distance + normal * 0.02f, sunDirection, far, number, true))
								light = light + sun * facing;
							seen[ray] = hit->m_color * light;
						}
						GetSides(rays, seen, sides);
						for (int color = 0; color < 3; color++)
						{
							float *values = m_floors[j].m_light[height].m_values[color];
							float parts[6];
							for (int side = 0; side < 6; side++)
								parts[side] = std::clamp(sides[side][color] / std::max(openSides[side][color], 0.01f), 0.0f, 2.5f);
							values[0] = (parts[0] + parts[1] + parts[2] + parts[3] + parts[4] + parts[5]) / 6.0f;
							for (int axis = 0; axis < 3; axis++)
								values[1 + axis] = (parts[axis * 2] - parts[axis * 2 + 1]) * 0.5f;
						}
					}
				}
			}
		};
		WorkTogether(work);
		m_places = {};
	}
	static void GetSides(const Vec *rays, const Vec *seen, Vec *sides)
	{
		for (int side = 0; side < 6; side++)
		{
			Vec sum = { 0.0f, 0.0f, 0.0f };
			float all = 0.0f;
			for (int i = 0; i < NUM_RAYS; i++)
			{
				const float weight = std::max(rays[i][side / 2] * (side & 1 ? -1.0f : 1.0f), 0.0f);
				sum = sum + seen[i] * weight;
				all += weight;
			}
			sides[side] = sum * (1.0f / all);
		}
	}
	// Each square of the ground gets a place on each surface that something could stand on
	void FindFloors()
	{
		Box box;
		auto isFloor = [](const ProbeTriangle &triangle, Vec &normal)
		{
			const Vec a = Load(triangle.m_corners[0]);
			normal = Cross(Load(triangle.m_corners[1]) - a, Load(triangle.m_corners[2]) - a);
			return triangle.m_density == 1.0f && std::fabs(normal.y) > 0.6f * std::sqrt(Dot(normal, normal));
		};
		Vec normal;
		for (const ProbeTriangle &triangle : m_input)
		{
			if (isFloor(triangle, normal))
			{
				for (const auto &corner : triangle.m_corners)
					box.Add(Load(corner));
			}
		}
		if (box.m_low.x > box.m_high.x)
			return;
		m_left = (int)std::floor(box.m_low.x / CELL);
		m_front = (int)std::floor(box.m_low.z / CELL);
		m_width = (int)std::floor(box.m_high.x / CELL) - m_left + 1;
		m_depth = (int)std::floor(box.m_high.z / CELL) - m_front + 1;
		std::vector<std::vector<float>> heights((size_t)m_width * m_depth);
		for (const ProbeTriangle &triangle : m_input)
		{
			if (!isFloor(triangle, normal))
				continue;
			const Vec corners[3] = { Load(triangle.m_corners[0]), Load(triangle.m_corners[1]), Load(triangle.m_corners[2]) };
			const Vec low = Least(corners[0], Least(corners[1], corners[2])), high = Most(corners[0], Most(corners[1], corners[2]));
			for (int z = (int)std::ceil(low.z / CELL - 0.5f); z <= (int)std::floor(high.z / CELL - 0.5f); z++)
			{
				for (int x = (int)std::ceil(low.x / CELL - 0.5f); x <= (int)std::floor(high.x / CELL - 0.5f); x++)
				{
					const float atX = (x + 0.5f) * CELL, atZ = (z + 0.5f) * CELL;
					int inside = 0;
					for (int i = 0; i < 3; i++)
					{
						const Vec a = corners[i], b = corners[(i + 1) % 3];
						inside += (b.x - a.x) * (atZ - a.z) - (b.z - a.z) * (atX - a.x) >= 0.0f ? 1 : -1;
					}
					const int column = GetColumn(x, z);
					if (std::abs(inside) == 3 && column >= 0)
						heights[column].push_back(corners[0].y - (normal.x * (atX - corners[0].x) + normal.z * (atZ - corners[0].z)) / normal.y);
				}
			}
		}
		m_columns.reserve(heights.size() + 1);
		for (size_t i = 0; i < heights.size(); i++)
		{
			std::vector<float> &here = heights[i];
			m_columns.push_back((int)m_floors.size());
			std::sort(here.begin(), here.end());
			for (size_t j = 0; j < here.size(); j++)
			{
				if (j + 1 < here.size() && here[j + 1] - here[j] < SAME_FLOOR)		// the upper one is seen
					continue;
				m_floors.push_back({ here[j], {} });
				m_places.push_back({ ((int)(i % m_width) + m_left + 0.5f) * CELL, 0.0f, ((int)(i / m_width) + m_front + 0.5f) * CELL });
			}
		}
		m_columns.push_back((int)m_floors.size());
	}

	std::thread m_thread;
	std::atomic<bool> m_isDone{ false };
	std::vector<ProbeTriangle> m_input;
	ProbeLight m_light;
	int m_left = 0, m_front = 0, m_width = 0, m_depth = 0;
	std::vector<int> m_columns;		// the first floor of each
	std::vector<Floor> m_floors;
	std::vector<Vec> m_places;
};
Probes s_probes;
std::unique_ptr<Tree> s_tree;

}

void PortStartProbes(std::vector<ProbeTriangle> &triangles, const ProbeLight &light) { s_probes.Start(triangles, light); }
void PortClearProbes() { s_probes.Clear(); }
bool PortGetProbe(const float *place, float values[NUM_PROBE_CONSTANTS][4])
{
	Values result;
	if (!s_probes.Get(Load(place), result))
		return false;
	for (int i = 0; i < NUM_PROBE_CONSTANTS * 4; i++)
		values[i / 4][i % 4] = result.m_values[i / 4][i % 4];
	return true;
}

void PortStartSunRays(const std::vector<ProbeTriangle> &triangles)
{
	s_tree = std::make_unique<Tree>();
	s_tree->Build(triangles);
}
void PortEndSunRays() { s_tree.reset(); }
void PortTraceSun(const float *direction, const std::vector<float> &places, std::vector<unsigned char> &seen)
{
	const size_t count = places.size() / 3;
	seen.assign(count, 0);
	std::atomic<size_t> next{ 0 };
	WorkTogether([&]
	{
		for (size_t i; (i = next.fetch_add(4096)) < count; )
		{
			for (size_t j = i; j < std::min(i + 4096, count); j++)
			{
				float distance = 2000.0f;
				seen[j] = !s_tree->Trace(Load(&places[j * 3]), Load(direction), distance, (uint32_t)j, true);
			}
		}
	});
}
