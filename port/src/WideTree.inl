// The compiler takes two registers of SSE or NEON for eight numbers where there is no larger one.
// Products and sums are not fused (FMA): it saves little here, and the light would depend on the processor
#include "WideTree.h"
#pragma GCC diagnostic ignored "-Wpsabi"		// nothing here is called from elsewhere with such a register
#if defined(__SSE2__)
#include <immintrin.h>
#endif

namespace
{
typedef float Wide __attribute__((vector_size(32)));
typedef int WideInt __attribute__((vector_size(32)));
typedef uint32_t WideBits __attribute__((vector_size(32)));

inline __attribute__((always_inline)) Wide Load(const float *from) { return *(const Wide *)from; }
inline __attribute__((always_inline)) Wide Fill(float value) { return Wide{} + value; }
// Without registers of this size the compiler would choose one number after the other, which takes longer than all the rest
inline __attribute__((always_inline)) Wide Choose(WideInt mask, Wide a, Wide b) { return (Wide)((mask & (WideInt)a) | (~mask & (WideInt)b)); }
#if defined(__AVX__)
inline __attribute__((always_inline)) Wide Least(Wide a, Wide b) { return (Wide)_mm256_min_ps((__m256)a, (__m256)b); }		// b when one is no number
inline __attribute__((always_inline)) Wide Most(Wide a, Wide b) { return (Wide)_mm256_max_ps((__m256)a, (__m256)b); }
#elif defined(__SSE2__)
struct Halves { __m128 m_parts[2]; };
inline __attribute__((always_inline)) Halves Divide(Wide a) { Halves halves; __builtin_memcpy(&halves, &a, sizeof(a)); return halves; }
inline __attribute__((always_inline)) Wide Join(__m128 a, __m128 b) { const Halves halves = { { a, b } }; Wide made; __builtin_memcpy(&made, &halves, sizeof(made)); return made; }
inline __attribute__((always_inline)) Wide Least(Wide a, Wide b) { const Halves x = Divide(a), y = Divide(b); return Join(_mm_min_ps(x.m_parts[0], y.m_parts[0]), _mm_min_ps(x.m_parts[1], y.m_parts[1])); }
inline __attribute__((always_inline)) Wide Most(Wide a, Wide b) { const Halves x = Divide(a), y = Divide(b); return Join(_mm_max_ps(x.m_parts[0], y.m_parts[0]), _mm_max_ps(x.m_parts[1], y.m_parts[1])); }
#else
inline __attribute__((always_inline)) Wide Least(Wide a, Wide b) { return Choose(a < b, a, b); }
inline __attribute__((always_inline)) Wide Most(Wide a, Wide b) { return Choose(a > b, a, b); }
#endif
// A bit for each of the eight
inline __attribute__((always_inline)) unsigned int GetBits(WideInt mask)
{
#if defined(__AVX__)
	return _mm256_movemask_ps((__m256)mask);
#elif defined(__SSE2__)
	__m128 halves[2];
	__builtin_memcpy(halves, &mask, sizeof(halves));
	return _mm_movemask_ps(halves[0]) | _mm_movemask_ps(halves[1]) << 4;
#else
	const WideInt parts = mask & WideInt{ 1, 2, 4, 8, 16, 32, 64, 128 };
	return parts[0] | parts[1] | parts[2] | parts[3] | parts[4] | parts[5] | parts[6] | parts[7];
#endif
}
}

int TRACE_NAME(const WideNode *nodes, const WideLeaf *leaves, WideRay &ray)
{
	struct Waiting { float m_near; int m_next; } stack[256];
	int size = 0, found = -1;
	Wide from[3], to[3], inverse[3];
	for (int i = 0; i < 3; i++)
	{
		const float way = ray.m_to[i], positive = way < 0.0f ? -way : way;
		from[i] = Fill(ray.m_from[i]);
		to[i] = Fill(way);
		inverse[i] = Fill(1.0f / (positive < 1.0e-8f ? 1.0e-8f : way));
	}
	stack[size++] = { 0.0f, 0 };
	while (size)
	{
		const Waiting next = stack[--size];
		if (next.m_near > ray.m_distance)
			continue;
		if (next.m_next >= 0)
		{
			const WideNode &node = nodes[next.m_next];
			Wide start = Fill(0.0f), end = Fill(ray.m_distance);
			for (int i = 0; i < 3; i++)
			{
				const Wide a = (Load(node.m_low[i]) - from[i]) * inverse[i], b = (Load(node.m_high[i]) - from[i]) * inverse[i];
				start = Most(start, Least(a, b));
				end = Least(end, Most(a, b));
			}
			// The nearest one comes to the top
			const int first = size;
			for (unsigned int bits = GetBits(start <= end); bits && size < 256; bits &= bits - 1)
			{
				const int i = __builtin_ctz(bits);
				const Waiting added = { start[i], node.m_next[i] };
				int at = size++;
				for (; at > first && stack[at - 1].m_near < added.m_near; at--)
					stack[at] = stack[at - 1];
				stack[at] = added;
			}
			continue;
		}
		const WideLeaf &leaf = leaves[~next.m_next];
		const Wide aX = Load(leaf.m_a[0]), aY = Load(leaf.m_a[1]), aZ = Load(leaf.m_a[2]), bX = Load(leaf.m_b[0]), bY = Load(leaf.m_b[1]), bZ = Load(leaf.m_b[2]);
		const Wide pX = to[1] * bZ - to[2] * bY, pY = to[2] * bX - to[0] * bZ, pZ = to[0] * bY - to[1] * bX;
		const Wide large = aX * pX + aY * pY + aZ * pZ;
		const Wide tX = from[0] - Load(leaf.m_start[0]), tY = from[1] - Load(leaf.m_start[1]), tZ = from[2] - Load(leaf.m_start[2]);
		const Wide qX = tY * aZ - tZ * aY, qY = tZ * aX - tX * aZ, qZ = tX * aY - tY * aX;
		const WideInt isFlat = (large < 1.0e-9f) & (large > -1.0e-9f);
		const Wide divisor = Choose(isFlat, Fill(1.0f), large);
		const Wide u = (tX * pX + tY * pY + tZ * pZ) / divisor, v = (to[0] * qX + to[1] * qY + to[2] * qZ) / divisor, at = (bX * qX + bY * qY + bZ * qZ) / divisor;
		WideInt isHit = ~isFlat & (u >= 0.0f) & (v >= 0.0f) & (u + v <= 1.0f) & (at >= 0.001f) & (at < ray.m_distance);
		if (leaf.m_hasHoles)
		{
			const WideBits chance = ((*(const WideBits *)leaf.m_chance ^ ray.m_number * 2654435761u) >> 8) & 1023u;
			isHit &= __builtin_convertvector((WideInt)chance, Wide) < Load(leaf.m_density);
		}
		for (unsigned int bits = GetBits(isHit); bits; bits &= bits - 1)
		{
			const int i = __builtin_ctz(bits);
			if (at[i] >= ray.m_distance)
				continue;
			ray.m_distance = at[i];
			found = leaf.m_first + i;
			if (ray.m_any)
				return found;
		}
	}
	return found;
}
