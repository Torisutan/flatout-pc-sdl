// Sorting by a key of 32 bits.
// File name: inferred, see RadixSort.h.
#include <malloc.h>
#include <string.h>
#include "RadixSort.h"

#ifdef __PSP__
// port: the same order in less time. Most lists have 5 to 150 entries, where four tables of 256 numbers are more work than the entries. Pieces of 8 are put
// in order and then merged. There is only one order that keeps equal keys as they were
static void SortEntries(RadixSortEntry *entries, RadixSortEntry *sorted, void **values, unsigned int count)
{
	enum { PIECE = 8 };
	unsigned int start, i;
	for (start = 0; start < count; start += PIECE)
	{
		RadixSortEntry *first = entries + start, *end = entries + (count - start < PIECE ? count : start + PIECE);
		for (RadixSortEntry *next = first + 1; next < end; next++)
		{
			RadixSortEntry entry = *next;
			RadixSortEntry *place = next;
			for (; place > first && place[-1].m_key > entry.m_key; place--)
				*place = place[-1];
			*place = entry;
		}
	}
	for (unsigned int size = PIECE; size < count; size *= 2)
	{
		RadixSortEntry *to = sorted;
		for (start = 0; start < count; start += size * 2)
		{
			const RadixSortEntry *left = entries + start, *leftEnd = entries + (count - start < size ? count : start + size);
			const RadixSortEntry *right = leftEnd, *rightEnd = entries + (count - start < size * 2 ? count : start + size * 2);
			if (right < rightEnd && leftEnd[-1].m_key > right->m_key)
			{
				while (left < leftEnd && right < rightEnd)
					*to++ = right->m_key < left->m_key ? *right++ : *left++;
			}
			while (left < leftEnd)
				*to++ = *left++;
			while (right < rightEnd)
				*to++ = *right++;
		}
		to = entries;
		entries = sorted;
		sorted = to;
	}
	for (i = 0; i < count; i++)
		values[i] = entries[i].m_value;
}
#endif

// FUNCTION: FLATOUT 0x004d9100
// name: inferred - sorts the values by their keys, one pass for each byte of the key
void RadixSort(const float *keys, void **values, unsigned int count, int descending)
{
	RadixSortEntry *entries = (RadixSortEntry *)_alloca(count * sizeof(RadixSortEntry));
	RadixSortEntry *sorted = (RadixSortEntry *)_alloca(count * sizeof(RadixSortEntry));
	unsigned int i;
#ifdef __PSP__
	for (i = 0; i < count; i++)	// port: see above
	{
		unsigned int bits = *(const unsigned int *)&keys[i];
		entries[i].m_value = values[i];
		entries[i].m_key = descending ? bits ^ (((bits >> 31) - 1) & 0x7FFFFFFF) : bits ^ (((int)bits >> 31) | 0x80000000);
	}
	SortEntries(entries, sorted, values, count);
	return;
#endif
	int positions[4][256];
	memset(positions, 0, sizeof(positions));
	if (descending)
	{
		for (i = 0; i < count; i++)
		{
			unsigned int bits = *(const unsigned int *)&keys[i];
			unsigned int key = bits ^ (((bits >> 31) - 1) & 0x7FFFFFFF);
			entries[i].m_value = values[i];
			entries[i].m_key = key;
			unsigned int byte0 = key & 0xFF;
			unsigned int byte1 = (key >> 8) & 0xFF;
			unsigned int byte2 = (key >> 16) & 0xFF;
			unsigned int byte3 = key >> 24;
			positions[0][byte0]++;
			positions[1][byte1]++;
			positions[2][byte2]++;
			positions[3][byte3]++;
		}
	}
	else
	{
		for (i = 0; i < count; i++)
		{
			unsigned int bits = *(const unsigned int *)&keys[i];
			unsigned int key = bits ^ (((int)bits >> 31) | 0x80000000);
			entries[i].m_value = values[i];
			entries[i].m_key = key;
			unsigned int byte0 = key & 0xFF;
			unsigned int byte1 = (key >> 8) & 0xFF;
			unsigned int byte2 = (key >> 16) & 0xFF;
			unsigned int byte3 = key >> 24;
			positions[0][byte0]++;
			positions[1][byte1]++;
			positions[2][byte2]++;
			positions[3][byte3]++;
		}
	}

	// the counters become the place before the first entry of each value
	int sum0, sum1, sum2, sum3;
	sum0 = sum1 = sum2 = sum3 = 0;
	for (i = 0; i < 256; i++)
	{
		int next0 = positions[0][i] + sum0;
		int next1 = positions[1][i] + sum1;
		int next2 = positions[2][i] + sum2;
		int next3 = positions[3][i] + sum3;
		positions[0][i] = sum0 - 1;
		positions[1][i] = sum1 - 1;
		positions[2][i] = sum2 - 1;
		positions[3][i] = sum3 - 1;
		sum0 = next0;
		sum1 = next1;
		sum2 = next2;
		sum3 = next3;
	}
	for (i = 0; i < count; i++)
	{
		unsigned int key = entries[i].m_key;
		int index = positions[0][key & 0xFF] + 1;
		positions[0][key & 0xFF] = index;
		sorted[index].m_key = key;
		sorted[index].m_value = entries[i].m_value;
	}
	for (i = 0; i < count; i++)
	{
		unsigned int key = sorted[i].m_key;
		int index = positions[1][(key >> 8) & 0xFF] + 1;
		positions[1][(key >> 8) & 0xFF] = index;
		entries[index].m_key = key;
		entries[index].m_value = sorted[i].m_value;
	}
	for (i = 0; i < count; i++)
	{
		unsigned int key = entries[i].m_key;
		int index = positions[2][(key >> 16) & 0xFF] + 1;
		positions[2][(key >> 16) & 0xFF] = index;
		sorted[index].m_key = key;
		sorted[index].m_value = entries[i].m_value;
	}
	for (i = 0; i < count; i++)
		values[++positions[3][sorted[i].m_key >> 24]] = sorted[i].m_value;
}

// FUNCTION: FLATOUT 0x004d93e0
// name: inferred - the same as 0x4d9100 for whole numbers
void RadixSort(const unsigned int *keys, void **values, unsigned int count, int descending)
{
	RadixSortEntry *entries = (RadixSortEntry *)_alloca(count * sizeof(RadixSortEntry));
	RadixSortEntry *sorted = (RadixSortEntry *)_alloca(count * sizeof(RadixSortEntry));
	unsigned int i;
#ifdef __PSP__
	for (i = 0; i < count; i++)	// port: see above
	{
		entries[i].m_value = values[i];
		entries[i].m_key = descending ? ~keys[i] : keys[i];
	}
	SortEntries(entries, sorted, values, count);
	return;
#endif
	int positions[4][256];
	memset(positions, 0, sizeof(positions));
	if (descending)
	{
		for (i = 0; i < count; i++)
		{
			unsigned int key = ~keys[i];
			entries[i].m_value = values[i];
			entries[i].m_key = key;
			unsigned int byte0 = key & 0xFF;
			unsigned int byte1 = (key >> 8) & 0xFF;
			unsigned int byte2 = (key >> 16) & 0xFF;
			unsigned int byte3 = key >> 24;
			positions[0][byte0]++;
			positions[1][byte1]++;
			positions[2][byte2]++;
			positions[3][byte3]++;
		}
	}
	else
	{
		for (i = 0; i < count; i++)
		{
			unsigned int key = keys[i];
			entries[i].m_value = values[i];
			entries[i].m_key = key;
			unsigned int byte0 = key & 0xFF;
			unsigned int byte1 = (key >> 8) & 0xFF;
			unsigned int byte2 = (key >> 16) & 0xFF;
			unsigned int byte3 = key >> 24;
			positions[0][byte0]++;
			positions[1][byte1]++;
			positions[2][byte2]++;
			positions[3][byte3]++;
		}
	}

	// the counters become the place before the first entry of each value
	int sum0, sum1, sum2, sum3;
	sum0 = sum1 = sum2 = sum3 = 0;
	for (i = 0; i < 256; i++)
	{
		int next0 = positions[0][i] + sum0;
		int next1 = positions[1][i] + sum1;
		int next2 = positions[2][i] + sum2;
		int next3 = positions[3][i] + sum3;
		positions[0][i] = sum0 - 1;
		positions[1][i] = sum1 - 1;
		positions[2][i] = sum2 - 1;
		positions[3][i] = sum3 - 1;
		sum0 = next0;
		sum1 = next1;
		sum2 = next2;
		sum3 = next3;
	}
	for (i = 0; i < count; i++)
	{
		unsigned int key = entries[i].m_key;
		int index = positions[0][key & 0xFF] + 1;
		positions[0][key & 0xFF] = index;
		sorted[index].m_key = key;
		sorted[index].m_value = entries[i].m_value;
	}
	for (i = 0; i < count; i++)
	{
		unsigned int key = sorted[i].m_key;
		int index = positions[1][(key >> 8) & 0xFF] + 1;
		positions[1][(key >> 8) & 0xFF] = index;
		entries[index].m_key = key;
		entries[index].m_value = sorted[i].m_value;
	}
	for (i = 0; i < count; i++)
	{
		unsigned int key = entries[i].m_key;
		int index = positions[2][(key >> 16) & 0xFF] + 1;
		positions[2][(key >> 16) & 0xFF] = index;
		sorted[index].m_key = key;
		sorted[index].m_value = entries[i].m_value;
	}
	for (i = 0; i < count; i++)
		values[++positions[3][sorted[i].m_key >> 24]] = sorted[i].m_value;
}
